// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "AnalyzeJob.h"

#include <AnalyzeCommand.h>
#include <AnalyzeFinish.h>

#include <juce_events/juce_events.h>

#include <atomic>
#include <condition_variable>
#include <mutex>
#include <ostream>
#include <streambuf>
#include <string>
#include <thread>

namespace
{
// How long a destroyed job waits for its stopped run: the stop deletes the server's job, one request.
constexpr int stopWaitMs = 5000;
const juce::String cliPrefix = "a3tunes analyze: ";

// An ostream's buffer that hands over every whole line it is given.
class LineSink : public std::streambuf
{
public:
    explicit LineSink(std::function<void(const juce::String&)> l) : line(std::move(l)) {}
    ~LineSink() override { flushLine(); }

protected:
    int overflow(int c) override
    {
        if (c == traits_type::eof())
            return traits_type::not_eof(c);
        if (c == '\n')
            flushLine();
        else
            pending.push_back((char)c);
        return c;
    }

private:
    void flushLine()
    {
        const auto text = juce::String::fromUTF8(pending.data(), (int)pending.size()).trim();
        pending.clear();
        if (text.isNotEmpty())
            line(text);
    }

    std::function<void(const juce::String&)> line;
    std::string pending;
};

// "1 analysed, 0 skipped, 0 refused, 0 failed": the CLI's last line.
bool isSummary(const juce::String& line)
{
    return line.containsWholeWord("analysed") && line.contains(" skipped, ") && line.contains(" failed");
}

int countBefore(const juce::String& summary, const juce::String& word)
{
    const auto at = summary.indexOf(" " + word);
    if (at < 0)
        return 0;
    return summary.substring(0, at).fromLastOccurrenceOf(" ", false, false).getIntValue();
}

// A file's line of the CLI ("ok  /path/x.a3mkv  (detail)") as the window says it: "ok x.a3mkv: detail".
// The CLI's own hint at --force has no key here.
juce::String plainLine(const juce::String& line)
{
    static const juce::StringArray words{"ok", "skipped", "refused", "failed", "interrupted"};
    const auto word = line.upToFirstOccurrenceOf("  ", false, false);
    if (!words.contains(word) || !line.contains("  "))
        return line;
    return word + " " + analyzefinish::plainFileLine(line).replace("; --force analyses it again", "");
}

struct RunLines
{
    int analysed = 0, skipped = 0;
    int eventsRenewed = 0, cuesSet = 0;
    int eventsAdded = 0;           // skipped sets that had no 3D event and got them
    juce::StringArray eventsMissing; // "x.a3mkv: why" for a skipped set whose missing events were not made
    juce::StringArray sets;          // "x.a3mkv: <status>" a set, in order
    int enriched = 0, tagsSet = 0;
    bool noDiscogsToken = false;
    juce::StringArray notEnriched;        // "x.a3mkv: why"
    juce::StringArray notEnrichedReasons; // each why once
    juce::StringArray warnings; // the server's, as the CLI prints them ("warning: ...")
    juce::String firstFailure, error;
};

const juce::String warningPrefix = "warning: ";

// "1 analysed, 0 skipped (already analysed); 3D events renewed on 1; 2 hot cues set"; with the server's
// warnings "1 analysed, with warnings: the cue model failed; 0 skipped ...".
juce::String doneMessage(const RunLines& lines)
{
    auto message = juce::String(lines.analysed) + " analysed";
    if (!lines.warnings.isEmpty())
        message += ", with warnings: " + lines.warnings.joinIntoString("; ") + ";";
    else
        message += ",";
    message += " " + juce::String(lines.skipped) + " skipped (already analysed)";
    if (lines.eventsAdded > 0)
        message += "; 3D events added to " + juce::String(lines.eventsAdded)
                   + (lines.eventsAdded == 1 ? " set that had none" : " sets that had none");
    if (!lines.eventsMissing.isEmpty())
        message += "; 3D events still missing on " + lines.eventsMissing.joinIntoString("; ");
    if (lines.analysed == 0)
        return message;
    message += "; 3D events renewed on " + juce::String(lines.eventsRenewed) + "; " + juce::String(lines.cuesSet)
               + (lines.cuesSet == 1 ? " hot cue set" : " hot cues set");
    if (lines.enriched > 0)
        message += "; metadata looked up on " + juce::String(lines.enriched) + ", " + juce::String(lines.tagsSet)
                   + (lines.tagsSet == 1 ? " tag set" : " tags set");
    if (!lines.notEnriched.isEmpty())
        message += "; " + juce::String(lines.notEnriched.size()) + " not enriched: "
                   + lines.notEnrichedReasons.joinIntoString("; ");
    if (lines.noDiscogsToken)
        message += "; " + enrichset::noTokenHint;
    return message;
}

// One set's status, and a skipped set's 3D-events check, into the run's lines.
void countEvents(RunLines& lines, const juce::File& file, const analyzefinish::Analysed& analysed)
{
    lines.sets.add(file.getFileName() + ": " + analysed.status());
    if (!analysed.events)
        return;
    using State = analyzefinish::EventsCheck::State;
    if (analysed.events->state == State::added)
        ++lines.eventsAdded;
    if (analysed.events->state == State::notMade)
        lines.eventsMissing.add(file.getFileName() + ": " + analysed.events->line);
}

// The enrich step's outcome on one analysed set into the run's lines.
void countEnriched(RunLines& lines, const juce::File& file, const enrichset::Enriched& enriched)
{
    if (!enriched.ran)
        return;
    if (enriched.noToken)
    {
        lines.noDiscogsToken = true;
        return;
    }
    if (enriched.enriched)
    {
        ++lines.enriched;
        lines.tagsSet += enriched.tagsAdded.size();
        return;
    }
    lines.notEnriched.add(file.getFileName() + ": " + enriched.reason);
    lines.notEnrichedReasons.addIfNotAlreadyThere(enriched.reason);
}

AnalyzeReport reportOf(int exit, bool stopped, const RunLines& lines)
{
    AnalyzeReport report;
    report.stopped = stopped;
    report.ok = exit == 0 && !stopped;
    report.analysed = lines.analysed;
    report.skipped = lines.skipped;
    report.eventsRenewed = lines.eventsRenewed;
    report.eventsAdded = lines.eventsAdded;
    report.sets = lines.sets;
    report.cuesSet = lines.cuesSet;
    report.enriched = lines.enriched;
    report.tagsSet = lines.tagsSet;
    report.notEnriched = lines.notEnriched;
    report.noDiscogsToken = lines.noDiscogsToken;
    if (stopped)
        report.message = "cancelled; nothing more was written";
    else if (lines.error.isNotEmpty())
        report.message = lines.error;
    else if (!report.ok && lines.firstFailure.isNotEmpty())
        report.message = lines.firstFailure;
    else
        report.message = doneMessage(lines);
    return report;
}
} // namespace

struct AnalyzeJob::Inbox
{
    AnalyzeJob* owner = nullptr;
};

struct AnalyzeJob::Running
{
    std::atomic<bool> stop{false};
    std::mutex lock;
    std::condition_variable ended;
    bool finished = false;

    void markFinished()
    {
        {
            std::lock_guard<std::mutex> guard(lock);
            finished = true;
        }
        ended.notify_all();
    }

    void waitAtMost(int ms)
    {
        std::unique_lock<std::mutex> guard(lock);
        ended.wait_for(guard, std::chrono::milliseconds(ms), [this] { return finished; });
    }
};

AnalyzeJob::AnalyzeJob(AnalyzePlace p) : place(std::move(p)), inbox(std::make_shared<Inbox>())
{
    inbox->owner = this;
}

AnalyzeJob::~AnalyzeJob()
{
    inbox.reset(); // from here nothing the worker posts reaches this job
    if (running == nullptr)
        return;
    running->stop = true;
    running->waitAtMost(stopWaitMs);
}

bool AnalyzeJob::start(juce::Array<juce::File> files, bool force, juce::Array<juce::File> inUse)
{
    if (busy() || files.isEmpty())
        return false;
    const auto run = ++runNumber;
    running = std::make_shared<Running>();
    std::weak_ptr<Inbox> to = inbox;
    // The thread owns copies of all it uses: the job may be gone before it ends.
    std::thread([place = place, files, force, inUse, state = running, to, run] {
        const auto post = [to](std::function<void(AnalyzeJob&)> call) {
            juce::MessageManager::callAsync([to, call = std::move(call)] {
                if (auto in = to.lock())
                    call(*in->owner);
            });
        };
        const auto say = [&post](const juce::String& text) {
            post([text](AnalyzeJob& job) {
                if (job.onProgress)
                    job.onProgress(text);
            });
        };
        RunLines lines;
        int exit = 0;
        {
            LineSink outLines([&](const juce::String& line) {
                if (isSummary(line))
                {
                    lines.analysed += countBefore(line, "analysed");
                    lines.skipped += countBefore(line, "skipped");
                    return;
                }
                if (line.startsWith(warningPrefix))
                    lines.warnings.addIfNotAlreadyThere(line.substring(warningPrefix.length()));
                if (lines.firstFailure.isEmpty() && (line.startsWith("failed ") || line.startsWith("refused ")))
                    lines.firstFailure = analyzefinish::plainFileLine(line);
                say(plainLine(line));
            });
            LineSink errLines([&](const juce::String& line) {
                if (lines.error.isEmpty())
                    lines.error = line.startsWith(cliPrefix) ? line.substring(cliPrefix.length()) : line;
            });
            std::ostream out(&outLines), err(&errLines);
            const auto stop = [state] { return state->stop.load(); };
            for (const auto& file : files)
            {
                if (stop())
                    break;
                try
                {
                    analyzefinish::Server server{{}, place.environment, place.home, place.makeClient, place.enrich, place.key};
                    server.inUse = [&inUse](const juce::File& set) { return inUse.contains(set); };
                    const auto analysed = analyzefinish::analyzeAndFinish(file, server, force, stop, {}, out, err);
                    exit = std::max(exit, analysed.ok ? 0 : 2);
                    lines.eventsRenewed += analysed.finished.eventsRenewed ? 1 : 0;
                    countEvents(lines, file, analysed);
                    lines.cuesSet += analysed.finished.cuesSet;
                    countEnriched(lines, file, analysed.enriched);
                }
                catch (const std::exception& e)
                {
                    err << "an unexpected error: " << e.what() << "\n";
                    exit = 2;
                }
                if (lines.error.isNotEmpty())
                    break; // the server cannot be used: the next set would hear the same
            }
        }
        const auto report = reportOf(exit, state->stop.load(), lines);
        state->markFinished();
        post([run, report](AnalyzeJob& job) { job.finished(run, report); });
    }).detach();
    return true;
}

void AnalyzeJob::cancel()
{
    if (running != nullptr)
        running->stop = true;
}

bool AnalyzeJob::busy() const
{
    return running != nullptr;
}

void AnalyzeJob::finished(int run, const AnalyzeReport& report)
{
    if (run != runNumber)
        return;
    running.reset();
    if (onFinished)
        onFinished(report);
}

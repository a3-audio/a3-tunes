// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "SeparationQueue.h"

#include "SeparationSettings.h"

#include <AnalyzeFinish.h>
#include <SeparationServer.h>
#include <ToolRunner.h>

#include <juce_events/juce_events.h>

#include <atomic>
#include <condition_variable>
#include <map>
#include <mutex>
#include <sstream>
#include <thread>

namespace
{
// How long a destroyed queue waits for its stopped job: the stop deletes the server's job, which
// is one request; a server that does not answer must not hold the window's close for minutes.
constexpr int stopWaitMs = 5000;

const juce::String redacted = "[token]";

juce::String twoDigits(juce::int64 value)
{
    return juce::String(value).paddedLeft('0', 2);
}

// The codes Settings' Check connection already says in plain words.
bool checkFailureCode(const juce::String& code)
{
    return code == "unauthorized" || code == serviceerror::unreachable || code == serviceerror::tls
           || code == "warming_up" || code == "busy" || code == serviceerror::incompatible;
}

juce::String withoutToken(const juce::String& text, const juce::String& token)
{
    return token.isEmpty() ? text : text.replace(token, redacted);
}

// The token the place's server is reached with, to take it out of any text; empty when there is none.
juce::String tokenOf(const SeparationPlace& place)
{
    juce::String problem;
    const auto endpoint = resolveSeparationEndpoint({}, place.environment, place.home, problem);
    return endpoint ? endpoint->token : juce::String();
}

AnalyseOutcome analyseSafely(const SetAnalyser& analyse, const juce::File& set, const SeparationHooks& hooks)
{
    try
    {
        return analyse(set, hooks);
    }
    catch (const std::exception& e)
    {
        AnalyseOutcome outcome;
        outcome.message = "an unexpected error: " + juce::String(e.what());
        return outcome;
    }
    catch (...)
    {
        AnalyseOutcome outcome;
        outcome.message = "an unexpected error";
        return outcome;
    }
}

SeparationOutcome runSafely(const SeparationRunner& run, const SeparationRequest& request, const SeparationHooks& hooks)
{
    try
    {
        return run(request, hooks);
    }
    catch (const std::exception& e)
    {
        SeparationOutcome outcome;
        outcome.message = "Separation failed with an unexpected error: " + juce::String(e.what());
        return outcome;
    }
    catch (...)
    {
        SeparationOutcome outcome;
        outcome.message = "Separation failed with an unexpected error";
        return outcome;
    }
}
} // namespace

juce::String describeSeparationFailure(const PrepareFailure& failure, const juce::String& token)
{
    juce::String text;
    if (failure.stopped)
        text = "Cancelled: the server's job was deleted; nothing was written to the library.";
    else if (failure.serviceCode == "too_long")
        text = "The server refused the track: it takes 20 minutes at most.";
    else if (checkFailureCode(failure.serviceCode))
        text = describeCheckFailure({failure.serviceCode, failure.message}, token);
    else if (failure.serviceCode.isNotEmpty())
        text = "Separation failed: " + failure.message;
    else
        text = "Separation not done: " + failure.message;
    if (failure.keptStems != juce::File())
        text << " The separated stems (already paid for) are kept in " << failure.keptStems.getFullPathName() << ".";
    return withoutToken(text, token);
}

juce::String separationStageText(const juce::String& stage)
{
    static const std::map<juce::String, juce::String> words{
        {"", "checking the server"},
        {"upload", "uploading the track"},
        {"queued", "waiting for a GPU"},
        {"running", "separating on the server"},
        {"grid", "grid in: writing the track"},
        {"write", "writing the .a3mkv"},
        {"enrich", "looking up the metadata"},
        {"download", "downloading the stems"},
        {"stems", "adding the stems"},
        {"events", "making the 3D events"},
        {"analyze", "analysing on the server"},
        {"finish", "making the 3D events and hot cues"},
        {"keep", "keeping the paid stems"},
    };
    const auto found = words.find(stage);
    return found != words.end() ? found->second : stage;
}

juce::String elapsedText(double milliseconds)
{
    const auto seconds = (juce::int64)std::max(0.0, milliseconds) / 1000;
    const auto hours = seconds / 3600, minutes = seconds / 60 % 60, rest = seconds % 60;
    if (hours > 0)
        return juce::String(hours) + ":" + twoDigits(minutes) + ":" + twoDigits(rest);
    return juce::String(minutes) + ":" + twoDigits(rest);
}

namespace
{
// Stage 1's set into the library, as soon as it is written: the runner's own placeInLibrary.
std::function<std::optional<juce::File>(const juce::File&, juce::String&)>
placeSetInLibrary(const SeparationRequest& request, const SeparationHooks& hooks, SeparationOutcome& outcome)
{
    return [&request, &hooks, &outcome](const juce::File& written, juce::String& problem) -> std::optional<juce::File> {
        request.folder.createDirectory();
        const auto placed = placeInLibrary(written, request.folder, request.input.getFileNameWithoutExtension(), request.choice);
        if (!placed.ok)
        {
            problem = "not put into the library: " + placed.problem;
            return std::nullopt;
        }
        outcome.placed = placed.file;
        outcome.tookAnotherName = placed.tookAnotherName;
        if (hooks.onPlaced)
            hooks.onPlaced(placed.file);
        return placed.file;
    };
}

// prepare's end, for the queue: a set without stems or without events is in the library and playable.
void readPrepareResult(int code, const PrepareFailure& failure, const juce::String& lastError, const juce::String& token,
                       SeparationOutcome& outcome)
{
    if (code == 0 || code == prepareNotAnalysed)
    {
        outcome.ok = outcome.placed != juce::File();
        outcome.analysed = true;
        if (code == prepareNotAnalysed)
            outcome.notFinished = withoutToken(lastError, token);
        return;
    }
    if (code == prepareStemsMissing && failure.setWithoutStems != juce::File())
    {
        outcome.ok = true;
        outcome.analysed = true;
        outcome.placed = failure.setWithoutStems;
        outcome.stopped = failure.stopped;
        outcome.stemsMissing = failure.stopped ? juce::String("cancelled")
                                               : withoutToken(failure.message, token);
        return;
    }
    outcome.placed = juce::File();
    outcome.stopped = failure.stopped;
    outcome.message = describeSeparationFailure(failure, token);
}

// The last line prepare wrote to its error stream, without its "a3tunes prepare: " prefix.
juce::String lastLineOf(const std::ostringstream& err)
{
    juce::StringArray lines;
    lines.addLines(juce::String(err.str()));
    lines.removeEmptyStrings();
    return lines.isEmpty() ? juce::String() : lines[lines.size() - 1].fromFirstOccurrenceOf("a3tunes prepare: ", false, false);
}
} // namespace

SeparationRunner prepareRunner(SeparationPlace place)
{
    return [place](const SeparationRequest& request, const SeparationHooks& hooks) {
        SeparationOutcome outcome;
        const auto root = place.workRoot != juce::File() ? place.workRoot
                                                         : juce::File::getSpecialLocation(juce::File::tempDirectory);
        const auto staging = makeWorkDir(root);
        if (!staging)
        {
            outcome.message = "Separation not done: no staging folder could be made in " + root.getFullPathName();
            return outcome;
        }
        outcome.stagingDir = *staging;

        PrepareOptions options;
        options.input = request.input;
        // Adding stems: prepare finds the set without stems where it is and adds them in place.
        options.out = request.addStems ? request.folder : *staging;
        options.models = request.models;
        PrepareEnvironment environment;
        environment.variables = place.environment;
        environment.home = place.home;
        environment.tempRoot = root;
        environment.seams.makeClient = place.makeClient;
        environment.seams.onStage = hooks.onStage;
        environment.seams.shouldStop = hooks.shouldStop;
        environment.seams.enrich = place.enrich;
        environment.seams.key = place.key;
        environment.seams.placeSet = placeSetInLibrary(request, hooks, outcome);
        environment.seams.onEnriched = [&outcome, &place](const enrichset::Enriched& enriched) {
            outcome.noDiscogsToken = enriched.noToken;
            if (enriched.ran && !enriched.enriched && !enriched.noToken)
                outcome.notEnriched = withoutToken(enriched.reason, tokenOf(place));
        };
        if (request.addStems)
            outcome.placed = request.folder.getChildFile(request.input.getFileNameWithoutExtension() + ".a3mkv");
        PrepareFailure failure;
        environment.seams.onFailure = [&failure](const PrepareFailure& f) { failure = f; };
        ProcessToolRunner tools; // the server path runs no tool
        std::ostringstream out, err;
        const auto code = prepare(options, environment, tools, out, err);
        readPrepareResult(code, failure, lastLineOf(err), tokenOf(place), outcome);
        return outcome;
    };
}

namespace
{
// A skipped set that had no 3D event: whether they were made now.
juce::String skippedEventsNote(const analyzefinish::Analysed& analysed)
{
    if (analysed.eventsAdded)
        return "; 3D events added";
    if (analysed.eventsMissing.isNotEmpty())
        return "; 3D events still missing: " + analysed.eventsMissing;
    return {};
}
} // namespace

SetAnalyser analyzeRunner(SeparationPlace place)
{
    return [place](const juce::File& set, const SeparationHooks& hooks) {
        const analyzefinish::Server server{{}, place.environment, place.home, place.makeClient, place.enrich, place.key};
        std::ostringstream out, err;
        const auto analysed = analyzefinish::analyzeAndFinish(set, server, false, hooks.shouldStop, hooks.onStage, out, err);
        AnalyseOutcome outcome;
        outcome.ok = analysed.ok;
        outcome.stopped = analysed.stopped;
        outcome.noDiscogsToken = analysed.ok && analysed.enriched.noToken;
        if (analysed.ok && analysed.enriched.ran && !analysed.enriched.enriched && !analysed.enriched.noToken)
            outcome.notEnriched = withoutToken(analysed.enriched.reason, tokenOf(place));
        if (!analysed.ok)
            outcome.message = withoutToken(analysed.problem, tokenOf(place));
        else if (analysed.skipped)
            outcome.message = "already analysed" + skippedEventsNote(analysed);
        else
            outcome.message = "analysed; " + analysed.finished.cuesLine;
        return outcome;
    };
}

juce::String QueueReport::summary() const
{
    juce::StringArray parts;
    parts.add(juce::String(finished) + " finished");
    if (notAnalysed > 0)
        parts.add(juce::String(notAnalysed) + " not analysed");
    if (stemsMissing > 0)
        parts.add(juce::String(stemsMissing) + " stems missing");
    if (failed > 0)
        parts.add(juce::String(failed) + " failed");
    if (cancelled > 0)
        parts.add(juce::String(cancelled) + " cancelled");
    // Last: these are finished too, so the counts before it still add up to the jobs.
    if (notEnriched > 0)
        parts.add(juce::String(notEnriched) + " not enriched");
    return juce::String(jobs()) + (jobs() == 1 ? " track: " : " tracks: ") + parts.joinIntoString(", ")
           + (noDiscogsToken ? "; " + enrichset::noTokenHint : juce::String());
}

juce::String QueueReport::details() const
{
    juce::StringArray lines{summary()};
    for (const auto& problem : problems)
        lines.add(problem.input.getFileName()
                  + (problem.notAnalysed    ? ": not analysed: "
                     : problem.stemsMissing ? ": stems missing: "
                     : problem.notEnriched  ? ": not enriched: "
                                            : ": ")
                  + problem.reason);
    return lines.joinIntoString("\n");
}

struct SeparationQueue::Inbox
{
    SeparationQueue* owner = nullptr;
};

struct SeparationQueue::Ended
{
    SeparationOutcome outcome;
    Placed placed;
    bool analysed = false; // the analyser ran on placed.file
    AnalyseOutcome analysis;
};

struct SeparationQueue::Running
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

namespace
{
// On the worker, after the runner: a stop that came meanwhile wins over a finished file; a finished
// file goes into the library; the staging folder goes, unless it still holds the paid result.
Placed finishOnWorker(const SeparationRequest& request, const std::atomic<bool>& stop, SeparationOutcome& outcome)
{
    Placed placed;
    if (outcome.ok && outcome.placed != juce::File())
    {
        // In the library already, since stage 1: a stop since then leaves it there, without its stems.
        placed.ok = true;
        placed.file = outcome.placed;
        placed.tookAnotherName = outcome.tookAnotherName;
        if (outcome.stagingDir != juce::File())
            outcome.stagingDir.deleteRecursively();
        return placed;
    }
    if (outcome.ok && stop.load())
    {
        outcome.ok = false;
        outcome.stopped = true;
        outcome.message = "Cancelled: nothing was written to the library.";
    }
    if (outcome.ok)
    {
        request.folder.createDirectory();
        placed = placeInLibrary(outcome.staged, request.folder, request.input.getFileNameWithoutExtension(), request.choice);
        if (!placed.ok)
        {
            outcome.ok = false;
            outcome.message = "Separated, but not put into the library: " + placed.problem + ". The file is kept at "
                              + outcome.staged.getFullPathName() + ".";
            return placed;
        }
    }
    if (outcome.stagingDir != juce::File())
        outcome.stagingDir.deleteRecursively();
    return placed;
}
} // namespace

SeparationQueue::SeparationQueue(SeparationRunner runner, std::function<double()> nowMs, SetAnalyser analyser)
    : run(std::move(runner)), analyse(std::move(analyser)), now(nowMs ? std::move(nowMs) : [] { return juce::Time::getMillisecondCounterHiRes(); }),
      inbox(std::make_shared<Inbox>())
{
    inbox->owner = this;
}

SeparationQueue::~SeparationQueue()
{
    inbox.reset(); // from here nothing the worker posts reaches this queue
    waiting.clear();
    if (running == nullptr)
        return;
    running->stop = true;
    running->waitAtMost(stopWaitMs);
}

bool SeparationQueue::add(SeparationRequest request)
{
    if (has(request.input))
        return false;
    waiting.push_back(std::move(request));
    if (!busy())
        startNext();
    else
    {
        current.waiting = (int)waiting.size();
        current.total = report.jobs() + 1 + current.waiting;
        changed();
    }
    return true;
}

void SeparationQueue::cancel()
{
    waiting.clear();
    if (running == nullptr)
        return;
    running->stop = true;
    current.waiting = 0;
    current.total = current.number;
    changed();
}

bool SeparationQueue::busy() const
{
    return running != nullptr;
}

bool SeparationQueue::has(const juce::File& input) const
{
    if (busy() && current.input == input)
        return true;
    for (const auto& request : waiting)
        if (request.input == input)
            return true;
    return false;
}

void SeparationQueue::startNext()
{
    if (waiting.empty())
        return;
    const auto request = waiting.front();
    waiting.pop_front();
    const auto job = ++jobNumber;
    running = std::make_shared<Running>();

    current = {};
    current.state = SeparationState::checking;
    current.input = request.input;
    current.analyseOnly = request.analyseOnly;
    current.startedMs = now();
    current.waiting = (int)waiting.size();
    current.number = report.jobs() + 1;
    current.total = current.number + current.waiting;

    std::weak_ptr<Inbox> to = inbox;
    // The thread owns copies of all it uses: the queue may be gone before it ends.
    std::thread([runner = run, analyser = analyse, request, state = running, to, job] {
        SeparationHooks hooks;
        hooks.onStage = [to, job](const juce::String& stage) {
            juce::MessageManager::callAsync([to, job, stage] {
                if (auto in = to.lock())
                    in->owner->stageReached(job, stage);
            });
        };
        hooks.shouldStop = [state] { return state->stop.load(); };
        hooks.onPlaced = [to, job](const juce::File& set) {
            juce::MessageManager::callAsync([to, job, set] {
                if (auto in = to.lock())
                    in->owner->setPlaced(job, set);
            });
        };
        Ended ended;
        if (request.analyseOnly)
        {
            ended.outcome.ok = true;
            ended.placed.ok = true;
            ended.placed.file = request.input;
        }
        else
        {
            ended.outcome = runSafely(runner, request, hooks);
            ended.placed = finishOnWorker(request, state->stop, ended.outcome);
        }
        // Right after its separation: the set in the library is analysed before the next track starts,
        // unless the runner made its events already.
        if (ended.outcome.ok && analyser && !ended.outcome.analysed)
        {
            ended.analysed = true;
            ended.analysis = analyseSafely(analyser, ended.placed.file, hooks);
        }
        state->markFinished();
        juce::MessageManager::callAsync([to, job, ended] {
            if (auto in = to.lock())
                in->owner->finished(job, ended);
        });
    }).detach();
    changed();
}

void SeparationQueue::stageReached(int job, const juce::String& stage)
{
    if (job != jobNumber || !busy())
        return;
    current.state = SeparationState::running;
    current.stage = stage;
    changed();
}

void SeparationQueue::setPlaced(int job, const juce::File& set)
{
    if (job != jobNumber || !busy())
        return;
    if (onPlaced)
        onPlaced(set);
}

void SeparationQueue::finished(int job, const Ended& ended)
{
    if (job != jobNumber)
        return;
    running.reset();
    const auto& outcome = ended.outcome;
    const auto& placed = ended.placed;
    const auto analysisFailed = (ended.analysed && !ended.analysis.ok) || outcome.notFinished.isNotEmpty();
    current.state = !outcome.ok                                   ? (outcome.stopped ? SeparationState::cancelled
                                                                                     : SeparationState::failed)
                    : analysisFailed && ended.analysis.stopped ? SeparationState::cancelled
                                                                 : SeparationState::done;
    current.stage = {};
    current.result = outcome.ok ? placed.file : juce::File();
    current.notAnalysed = outcome.ok && analysisFailed;
    current.stemsMissing = outcome.ok ? outcome.stemsMissing : juce::String();
    // The enrich step ran in the runner (the one upload) or in the analyser after it.
    const auto analyserEnriched = ended.analysed && ended.analysis.ok;
    current.notEnriched = !outcome.ok        ? juce::String()
                          : analyserEnriched ? ended.analysis.notEnriched
                                             : outcome.notEnriched;
    current.noDiscogsToken = outcome.ok && (analyserEnriched ? ended.analysis.noDiscogsToken : outcome.noDiscogsToken);
    if (!outcome.ok)
        current.message = outcome.message;
    else if (current.stemsMissing.isNotEmpty())
        current.message = placed.file.getFileName() + " is in the library, stems missing: " + current.stemsMissing
                          + ". Drop the track again to add them.";
    else if (current.notAnalysed)
        current.message = placed.file.getFileName() + " is in the library, not analysed: "
                          + (outcome.notFinished.isNotEmpty() ? outcome.notFinished
                             : ended.analysis.stopped         ? juce::String("cancelled")
                                                              : ended.analysis.message);
    else
        current.message = placed.tookAnotherName ? placed.file.getFileName() + ": the name was taken meanwhile"
                                                 : juce::String();
    current.waiting = (int)waiting.size();
    const auto last = current;
    count(last);
    changed();
    if (onFinished)
        onFinished(last);
    startNext();
    if (busy())
        return;
    const auto batch = report;
    report = {};
    if (onDrained)
        onDrained(batch);
}

void SeparationQueue::count(const SeparationSnapshot& job)
{
    if (job.state == SeparationState::cancelled)
        ++report.cancelled;
    else if (job.state == SeparationState::failed)
        ++report.failed;
    else if (job.stemsMissing.isNotEmpty())
        ++report.stemsMissing;
    else if (job.notAnalysed)
        ++report.notAnalysed;
    else
        ++report.finished;
    if (job.stemsMissing.isNotEmpty())
    {
        report.problems.push_back({job.input, job.stemsMissing, false, false, true});
        return;
    }
    if (job.state == SeparationState::failed || job.notAnalysed)
    {
        report.problems.push_back({job.input, job.notAnalysed ? job.message.fromFirstOccurrenceOf("not analysed: ", false, false)
                                                              : job.message,
                                   job.notAnalysed});
        return;
    }
    if (job.state != SeparationState::done)
        return;
    report.noDiscogsToken = report.noDiscogsToken || job.noDiscogsToken;
    if (job.notEnriched.isNotEmpty())
    {
        ++report.notEnriched;
        report.problems.push_back({job.input, job.notEnriched, false, true});
    }
}

void SeparationQueue::changed()
{
    if (onChange)
        onChange();
}

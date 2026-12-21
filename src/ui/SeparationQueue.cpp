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
        {"download", "downloading the stems"},
        {"analysis", "analysing tempo and sections"},
        {"waveform", "drawing the waveform"},
        {"write", "writing the .a3mkv"},
        {"analyze", "analysing on the server"},
        {"finish", "making the 3D events and hot cues"},
        {"enrich", "looking up the metadata"},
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
        options.out = *staging;
        options.models = request.models;
        options.analyze = false; // the queue's analyser runs the chain on the set in the library
        PrepareEnvironment environment;
        environment.variables = place.environment;
        environment.home = place.home;
        environment.tempRoot = root;
        environment.seams.makeClient = place.makeClient;
        environment.seams.onStage = hooks.onStage;
        environment.seams.shouldStop = hooks.shouldStop;
        PrepareFailure failure;
        environment.seams.onFailure = [&failure](const PrepareFailure& f) { failure = f; };
        ProcessToolRunner tools; // the server path runs no tool
        std::ostringstream out, err;
        if (prepare(options, environment, tools, out, err) == 0)
        {
            outcome.ok = true;
            outcome.staged = staging->getChildFile(request.input.getFileNameWithoutExtension() + ".a3mkv");
            return outcome;
        }
        outcome.stopped = failure.stopped;
        outcome.message = describeSeparationFailure(failure, tokenOf(place));
        return outcome;
    };
}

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
            outcome.message = "already analysed";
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
                  + (problem.notAnalysed ? ": not analysed: " : problem.notEnriched ? ": not enriched: " : ": ")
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
        // Right after its separation: the set in the library is analysed before the next track starts.
        if (ended.outcome.ok && analyser)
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

void SeparationQueue::finished(int job, const Ended& ended)
{
    if (job != jobNumber)
        return;
    running.reset();
    const auto& outcome = ended.outcome;
    const auto& placed = ended.placed;
    const auto analysisFailed = ended.analysed && !ended.analysis.ok;
    current.state = !outcome.ok                                   ? (outcome.stopped ? SeparationState::cancelled
                                                                                     : SeparationState::failed)
                    : analysisFailed && ended.analysis.stopped ? SeparationState::cancelled
                                                                 : SeparationState::done;
    current.stage = {};
    current.result = outcome.ok ? placed.file : juce::File();
    current.notAnalysed = outcome.ok && analysisFailed;
    current.notEnriched = outcome.ok && ended.analysed && ended.analysis.ok ? ended.analysis.notEnriched : juce::String();
    current.noDiscogsToken = outcome.ok && ended.analysed && ended.analysis.ok && ended.analysis.noDiscogsToken;
    if (!outcome.ok)
        current.message = outcome.message;
    else if (current.notAnalysed)
        current.message = placed.file.getFileName() + " is in the library, not analysed: "
                          + (ended.analysis.stopped ? juce::String("cancelled") : ended.analysis.message);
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
    else if (job.notAnalysed)
        ++report.notAnalysed;
    else
        ++report.finished;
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

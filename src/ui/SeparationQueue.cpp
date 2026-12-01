// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "SeparationQueue.h"

#include "SeparationSettings.h"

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
    return token.isEmpty() ? text : text.replace(token, redacted);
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
        {"events", "preparing the events"},
        {"write", "writing the .a3mkv"},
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
        juce::String problem;
        const auto endpoint = resolveSeparationEndpoint({}, place.environment, place.home, problem);
        outcome.message = describeSeparationFailure(failure, endpoint ? endpoint->token : juce::String());
        return outcome;
    };
}

struct SeparationQueue::Inbox
{
    SeparationQueue* owner = nullptr;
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

SeparationQueue::SeparationQueue(SeparationRunner runner, std::function<double()> nowMs)
    : run(std::move(runner)), now(nowMs ? std::move(nowMs) : [] { return juce::Time::getMillisecondCounterHiRes(); }),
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
    current.startedMs = now();
    current.waiting = (int)waiting.size();

    std::weak_ptr<Inbox> to = inbox;
    // The thread owns copies of all it uses: the queue may be gone before it ends.
    std::thread([runner = run, request, state = running, to, job] {
        SeparationHooks hooks;
        hooks.onStage = [to, job](const juce::String& stage) {
            juce::MessageManager::callAsync([to, job, stage] {
                if (auto in = to.lock())
                    in->owner->stageReached(job, stage);
            });
        };
        hooks.shouldStop = [state] { return state->stop.load(); };
        auto outcome = runSafely(runner, request, hooks);
        const auto placed = finishOnWorker(request, state->stop, outcome);
        state->markFinished();
        juce::MessageManager::callAsync([to, job, outcome, placed] {
            if (auto in = to.lock())
                in->owner->finished(job, outcome, placed);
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

void SeparationQueue::finished(int job, const SeparationOutcome& outcome, const Placed& placed)
{
    if (job != jobNumber)
        return;
    running.reset();
    current.state = outcome.ok ? SeparationState::done
                    : outcome.stopped ? SeparationState::cancelled
                                      : SeparationState::failed;
    current.stage = {};
    current.result = outcome.ok ? placed.file : juce::File();
    current.message = outcome.ok ? (placed.tookAnotherName ? placed.file.getFileName() + ": the name was taken meanwhile"
                                                           : juce::String())
                                 : outcome.message;
    current.waiting = (int)waiting.size();
    const auto ended = current;
    changed();
    if (onFinished)
        onFinished(ended);
    startNext();
}

void SeparationQueue::changed()
{
    if (onChange)
        onChange();
}

// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
// The GUI's separation job, without a component: one track at a time runs `prepare` on a worker
// thread (the server path, events included), the others wait in order. Each job goes
//   checking -> running(stage) -> done | failed | cancelled
// "checking" is prepare's own pre-checks (input, length, server address and token, the server's
// info and model set), the same as the CLI's because they are the CLI's; the stages after it are
// prepare's onStage names (upload, queued, running, download, analysis, waveform, events, write).
// The seam gives stages only, no fractions, so nothing here invents a percentage.
// A finished file is moved into the library folder by placeInLibrary (no half file, no clobbering).
// Every report reaches the owner on the message thread through MessageManager::callAsync, to a
// weak reference: a queue destroyed meanwhile hears nothing, and its running job is stopped.
#pragma once

#include "LibraryPlacement.h"

#include <Prepare.h>

#include <juce_core/juce_core.h>

#include <deque>
#include <functional>
#include <memory>

enum class SeparationState
{
    idle,
    checking,
    running,
    done,
    failed,
    cancelled
};

struct SeparationRequest
{
    juce::File input;  // the original-only track
    juce::File folder; // the first library folder
    juce::String models;
    PlaceChoice choice = PlaceChoice::newName;
};

// What a runner hears and asks while it works.
struct SeparationHooks
{
    std::function<void(const juce::String& stage)> onStage;
    std::function<bool()> shouldStop;
};

// What a runner gives back: the finished .a3mkv somewhere outside the library (staged), or why not
// in plain words. The queue removes `stagingDir` whatever happened.
struct SeparationOutcome
{
    bool ok = false;
    juce::File staged;
    juce::File stagingDir;
    bool stopped = false;
    juce::String message; // !ok: plain words, never the token
};

using SeparationRunner = std::function<SeparationOutcome(const SeparationRequest&, const SeparationHooks&)>;

// Where the real runner finds the server, the token and a place to work.
struct SeparationPlace
{
    juce::File home;
    juce::StringPairArray environment; // A3SEP_TOKEN
    SeparationClientFactory makeClient; // empty: the real client over libcurl
    juce::File workRoot;                // where the staging folders are made; the system temp when empty
};

// prepare on the server path into a fresh staging folder below workRoot.
SeparationRunner prepareRunner(SeparationPlace);

// The failure in plain words: the client's codes as Settings' Check connection says them (token
// rejected, no answer, warming up or busy), the 20-minute limit, a cancel; the token removed.
juce::String describeSeparationFailure(const PrepareFailure&, const juce::String& token);
// "checking the server", "uploading the track", "waiting for a GPU", ...
juce::String separationStageText(const juce::String& stage);
// "0:42", "12:05", "1:02:03"
juce::String elapsedText(double milliseconds);

struct SeparationSnapshot
{
    SeparationState state = SeparationState::idle;
    juce::File input;       // the running job's, or the last finished one's
    juce::String stage;     // running: prepare's stage name
    double startedMs = 0;   // when the running job started (the queue's clock)
    juce::String message;   // failed, cancelled: plain words; done: where the file went
    juce::File result;      // done: the .a3mkv in the library
    int waiting = 0;        // jobs queued behind the running one
};

class SeparationQueue
{
public:
    explicit SeparationQueue(SeparationRunner, std::function<double()> nowMs = {});
    // Stops the running job (its thread finishes the stop on its own) and drops the waiting ones.
    ~SeparationQueue();

    // Queues a job; it starts at once when none runs. False, and nothing changes, when the same
    // input runs or waits already.
    bool add(SeparationRequest);
    // Stops the running job (the server's job is deleted, nothing reaches the library) and drops
    // the waiting ones.
    void cancel();

    bool busy() const;
    bool has(const juce::File& input) const;
    const SeparationSnapshot& snapshot() const { return current; }

    // On the message thread, after every change of the snapshot.
    std::function<void()> onChange;
    // On the message thread, once per job that ended (done, failed or cancelled).
    std::function<void(const SeparationSnapshot&)> onFinished;

private:
    struct Inbox;
    struct Running;
    void startNext();
    void stageReached(int job, const juce::String& stage);
    void finished(int job, const SeparationOutcome&, const Placed&);
    void changed();

    SeparationRunner run;
    std::function<double()> now;
    std::shared_ptr<Inbox> inbox;
    std::shared_ptr<Running> running;
    std::deque<SeparationRequest> waiting;
    SeparationSnapshot current;
    int jobNumber = 0;

    JUCE_DECLARE_NON_COPYABLE(SeparationQueue)
};

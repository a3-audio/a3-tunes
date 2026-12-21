// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
// The GUI's separation job, without a component: one track at a time runs `prepare` on a worker
// thread (the server path), the others wait in order. Each job goes
//   checking -> running(stage) -> done | failed | cancelled
// "checking" is prepare's own pre-checks (input, length, server address and token, the server's
// info and model set), the same as the CLI's because they are the CLI's; the stages after it are
// prepare's onStage names (upload, queued, running, download, analysis, waveform, write), then the
// analyser's (analyze, finish). The seam gives stages only, no fractions, so nothing here invents a percentage.
// A finished file is moved into the library folder by placeInLibrary (no half file, no clobbering), the
// folder made if it is not there; then, right after, on the same worker, the queue's analyser (when it has
// one) runs the ANALYZE chain on the set in the library, as `a3tunes prepare` runs it after its write. A
// set whose analysis fails stays in the library (its stems are paid for) and the job ends done but "not
// analysed"; an analyse-only job runs the analyser alone on a set already there. A failed job never stops
// the queue: the next one starts, and once the queue runs dry it reports the batch (onDrained).
// Every report reaches the owner on the message thread through MessageManager::callAsync, to a
// weak reference: a queue destroyed meanwhile hears nothing, and its running job is stopped.
#pragma once

#include "LibraryPlacement.h"

#include <AnalyzeKey.h>
#include <Prepare.h>

#include <juce_core/juce_core.h>

#include <deque>
#include <vector>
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
    juce::File folder; // where the set goes: the first library folder, or a sub-folder of it (made if missing)
    juce::String models;
    PlaceChoice choice = PlaceChoice::newName;
    bool analyseOnly = false; // `input` is a set already in the library: only the analyser runs on it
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

// What the analyser gives back for a set in the library.
struct AnalyseOutcome
{
    bool ok = false;
    bool stopped = false;
    juce::String message; // !ok: plain words, never the token; ok: what was done
    juce::String notEnriched; // ok: why the enrich step did not enrich it (empty: it did, or it was off)
    bool noDiscogsToken = false; // ok: the enrich step found no token set (not a fault of the set)
};

// The ANALYZE chain on a set in the library; the hooks as a runner's.
using SetAnalyser = std::function<AnalyseOutcome(const juce::File& set, const SeparationHooks&)>;

// Where the real runner finds the server, the token and a place to work.
struct SeparationPlace
{
    juce::File home;
    juce::StringPairArray environment; // A3SEP_TOKEN
    SeparationClientFactory makeClient; // empty: the real client over libcurl
    juce::File workRoot;                // where the staging folders are made; the system temp when empty
    enrichset::Place enrich;            // the analyser's last step; off unless turned on (the window does)
    analyzekey::Place key;              // the analyser's key step; off unless turned on (the window does)
};

// prepare on the server path into a fresh staging folder below workRoot, without its analyze chain: the
// analyser runs that once the set is in the library, beside which its sidecar belongs.
SeparationRunner prepareRunner(SeparationPlace);
// analyzefinish::analyzeAndFinish on the set: prepare's own chain, the library's ANALYZE.
SetAnalyser analyzeRunner(SeparationPlace);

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
    bool analyseOnly = false; // the running job's, or the last finished one's
    bool notAnalysed = false; // done: the set is in the library, its analysis failed (`message` says why)
    juce::String notEnriched; // done and analysed: why the enrich step did not enrich it
    bool noDiscogsToken = false; // done and analysed: the enrich step found no Discogs token set
    int number = 0, total = 0; // the running job is track `number` of `total` in this run of the queue
};

// One job of a run that did not end as a finished set.
struct QueueProblem
{
    juce::File input;
    juce::String reason;
    bool notAnalysed = false; // the set is in the library without an analysis
    bool notEnriched = false; // finished, but the enrich step did not enrich it
};

// A run of the queue, from the first job added to an idle queue until it runs dry.
struct QueueReport
{
    int finished = 0;    // separated (or already there) and analysed
    int notAnalysed = 0; // in the library, analysis failed
    int notEnriched = 0; // of the finished: the enrich step did not enrich them
    bool noDiscogsToken = false; // the enrich step found no token set: the summary says enrichset::noTokenHint once
    int failed = 0;
    int cancelled = 0;
    std::vector<QueueProblem> problems; // the not analysed, the failed and the not enriched, in order

    int jobs() const { return finished + notAnalysed + failed + cancelled; }
    // "5 tracks: 3 finished, 1 not analysed, 1 failed"; a last "..., 1 not enriched" counts among the finished
    juce::String summary() const;
    // The summary, then a line per problem: "Song.wav: not analysed: the server is busy",
    // "Song.wav: not enriched: no Discogs token ...".
    juce::String details() const;
};

class SeparationQueue
{
public:
    // Without an analyser the jobs end with the set in the library, as before the ANALYZE chain.
    explicit SeparationQueue(SeparationRunner, std::function<double()> nowMs = {}, SetAnalyser analyser = {});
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
    // On the message thread, once the queue ran dry after a run, after the last onFinished.
    std::function<void(const QueueReport&)> onDrained;

private:
    struct Inbox;
    struct Running;
    void startNext();
    void stageReached(int job, const juce::String& stage);
    struct Ended;
    void finished(int job, const Ended&);
    void count(const SeparationSnapshot&);
    void changed();

    SeparationRunner run;
    SetAnalyser analyse;
    std::function<double()> now;
    std::shared_ptr<Inbox> inbox;
    std::shared_ptr<Running> running;
    std::deque<SeparationRequest> waiting;
    SeparationSnapshot current;
    QueueReport report; // the run so far
    int jobNumber = 0;

    JUCE_DECLARE_NON_COPYABLE(SeparationQueue)
};

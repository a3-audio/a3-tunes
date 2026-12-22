// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
// The library's ANALYZE, without a component: the chosen sets go through `a3tunes analyze`'s own path
// (analyzeLibrary, AnalyzeCommand.h) on a worker thread, one set after the other: the same server and
// token, the same upload (the four stems as one job a set), the answer stored under "analyze" in the
// file. Sets that hold an analysis already are skipped, as the CLI skips them without --force (start's
// `force` analyses them again). A set this run analysed is then finished (AnalyzeFinish.h): its 3D events
// made again by rules v5, hand events kept, and hot cues from the analysis on its free pads, into the file unless
// the rig keeps a sidecar beside it or the set is in use; then, when
// place.enrich is on, its metadata and Discogs tags (EnrichSet.h), whose failure is a note, never a failed run.
// What the CLI prints becomes progress lines; its summary and its failure the report, in plain words.
// Reports reach the owner on the message thread through MessageManager::callAsync, to a weak
// reference: a job destroyed meanwhile hears nothing, and its run is stopped.
#pragma once

#include <AnalyzeKey.h>
#include <EnrichSet.h>
#include <SeparationServer.h>

#include <juce_core/juce_core.h>

#include <functional>
#include <memory>

// Where the run finds the server and the token: as Settings' TokenPlace and the CLI read them.
struct AnalyzePlace
{
    juce::File home;
    juce::StringPairArray environment;  // A3SEP_TOKEN
    SeparationClientFactory makeClient; // empty: the real client over libcurl
    enrichset::Place enrich;            // the chain's last step; off unless turned on (the window does)
    analyzekey::Place key;              // the chain's key step; off unless turned on (the window does)
};

struct AnalyzeReport
{
    bool ok = false;      // every set analysed or skipped
    bool stopped = false; // cancelled, or the job was destroyed
    int analysed = 0, skipped = 0;
    int eventsRenewed = 0; // analysed sets whose 3D events rules v5 made again
    int eventsAdded = 0;   // skipped sets that had no 3D event and got them now
    juce::StringArray sets; // "x.a3mkv: events added", "x.a3mkv: skipped, events present", ...: one a set, in order
    int cuesSet = 0;       // hot cues put on free pads, over all sets
    int enriched = 0;      // analysed sets whose metadata was looked up
    int tagsSet = 0;       // tags the enrich step set, over all sets
    juce::StringArray notEnriched; // "x.a3mkv: why" for each analysed set the step could not enrich
    bool noDiscogsToken = false;   // the step found no token set: the message says enrichset::noTokenHint once
    juce::String message; // ok: what was done; else why not, without the CLI's prefix
};

class AnalyzeJob
{
public:
    explicit AnalyzeJob(AnalyzePlace);
    // Stops the running set (the server's job is deleted, nothing is written) and waits a little for it.
    ~AnalyzeJob();

    // False, and nothing starts, while a run is on or when `files` is empty. `force`: sets that hold an
    // analysis are analysed again (the CLI's --force). `inUse`: the sets open in Tunes or on a deck as the run starts;
    // their events and cues go into their sidecar, never into the file the window shows (its save then refuses
    // rather than write over them).
    bool start(juce::Array<juce::File> files, bool force = false, juce::Array<juce::File> inUse = {});
    void cancel();
    bool busy() const;

    // On the message thread: a line of the run ("the four stems of x.a3mkv", "upload: 3 of 9 MB", ...).
    std::function<void(const juce::String& line)> onProgress;
    // On the message thread, once a run ended.
    std::function<void(const AnalyzeReport&)> onFinished;

private:
    struct Inbox;
    struct Running;
    void finished(int run, const AnalyzeReport&);

    AnalyzePlace place;
    std::shared_ptr<Inbox> inbox;
    std::shared_ptr<Running> running;
    int runNumber = 0;

    JUCE_DECLARE_NON_COPYABLE(AnalyzeJob)
};

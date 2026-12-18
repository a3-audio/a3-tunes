// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
// The library's ANALYZE, without a component: the chosen sets go through `a3tunes analyze`'s own path
// (analyzeLibrary, AnalyzeCommand.h) on a worker thread, one set after the other: the same server and
// token, the same upload (the four stems as one job a set), the answer stored under "analyze" in the
// file. Sets that hold an analysis already are skipped, as the CLI skips them without --force.
// What the CLI prints becomes progress lines; its summary and its failure the report, in plain words.
// Reports reach the owner on the message thread through MessageManager::callAsync, to a weak
// reference: a job destroyed meanwhile hears nothing, and its run is stopped.
#pragma once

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
};

struct AnalyzeReport
{
    bool ok = false;      // every set analysed or skipped
    bool stopped = false; // cancelled, or the job was destroyed
    int analysed = 0, skipped = 0;
    juce::String message; // ok: what was done; else why not, without the CLI's prefix
};

class AnalyzeJob
{
public:
    explicit AnalyzeJob(AnalyzePlace);
    // Stops the running set (the server's job is deleted, nothing is written) and waits a little for it.
    ~AnalyzeJob();

    // False, and nothing starts, while a run is on or when `files` is empty.
    bool start(juce::Array<juce::File> files);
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

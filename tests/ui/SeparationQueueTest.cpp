// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
// The separation job without a window: its states, one job at a time, the queue, cancel, the
// library folder after a failure, a queue destroyed while its job runs; then the real runner
// (prepare on the server path) against the simulated server.
#include "ui/SeparationQueue.h"
#include "MessagePump.h"
#include "SeparationTestKit.h"
#include "TinyA3mkv.h"

#include <AnalyzeResult.h>
#include <AnalyzeStore.h>
#include <OneUpload.h>
#include <a3t/Reader.h>
#include <SeparationServer.h>
#include <SeparationToken.h>

#include <gtest/gtest.h>

#include <atomic>
#include <condition_variable>
#include <mutex>
#include <thread>

namespace
{
// A runner the test drives: it reports the stages it is given, then waits until released (or
// stopped), then writes a staged file or fails as told.
struct FakeRunner
{
    std::mutex lock;
    std::condition_variable wake;
    bool released = false;
    juce::StringArray stages{"upload", "queued", "running", "download"};
    bool fail = false;
    bool ignoresStop = false; // finishes its work whatever the stop says
    juce::String failMessage = "the server failed";
    juce::File workRoot;
    std::atomic<int> calls{0};
    std::atomic<int> runningNow{0};
    std::atomic<int> mostAtOnce{0};
    std::atomic<bool> sawStop{false};
    std::atomic<bool> ended{false};
    juce::StringArray inputs;

    void release()
    {
        std::lock_guard<std::mutex> guard(lock);
        released = true;
        wake.notify_all();
    }

    SeparationRunner runner()
    {
        return [this](const SeparationRequest& request, const SeparationHooks& hooks) {
            ++calls;
            const auto now = ++runningNow;
            mostAtOnce = std::max(mostAtOnce.load(), now);
            {
                std::lock_guard<std::mutex> guard(lock);
                inputs.add(request.input.getFileName());
            }
            for (const auto& stage : stages)
                hooks.onStage(stage);
            {
                std::unique_lock<std::mutex> guard(lock);
                while (!released && !(hooks.shouldStop() && !ignoresStop))
                    wake.wait_for(guard, std::chrono::milliseconds(5));
                released = false; // the next job waits again
            }
            SeparationOutcome outcome;
            outcome.stagingDir = workRoot.getNonexistentChildFile("stage", "");
            outcome.stagingDir.createDirectory();
            if (hooks.shouldStop())
                sawStop = true;
            if (hooks.shouldStop() && !ignoresStop)
            {
                outcome.stopped = true;
                outcome.message = "Cancelled";
            }
            else if (fail)
                outcome.message = failMessage;
            else
            {
                outcome.ok = true;
                outcome.staged = outcome.stagingDir.getChildFile(request.input.getFileNameWithoutExtension() + ".a3mkv");
                outcome.staged.replaceWithText("separated " + request.input.getFileName());
            }
            --runningNow;
            ended = true;
            return outcome;
        };
    }
};

// An analyser the test drives: it notes each set it is given (after which runner call), says its stages and
// fails the sets it is told to.
struct FakeAnalyser
{
    FakeRunner* runner = nullptr;
    juce::StringArray failFor; // set file names
    juce::String failMessage = "the server is busy";
    juce::StringArray notEnrichedFor; // set file names the enrich step could not enrich
    bool noDiscogsToken = false;      // the enrich step found no token (every set)
    std::mutex lock;
    juce::StringArray order; // "separate A.flac" / "analyse A.a3mkv", as they ran

    SetAnalyser analyser()
    {
        return [this](const juce::File& set, const SeparationHooks& hooks) {
            hooks.onStage("analyze");
            hooks.onStage("finish");
            {
                std::lock_guard<std::mutex> guard(lock);
                order.add("analyse " + set.getRelativePathFrom(set.getParentDirectory().getParentDirectory()));
            }
            AnalyseOutcome outcome;
            outcome.ok = !failFor.contains(set.getFileName()) && set.existsAsFile();
            if (!outcome.ok)
                outcome.message = failMessage;
            else if (notEnrichedFor.contains(set.getFileName()))
                outcome.notEnriched = "Discogs refused the token";
            outcome.noDiscogsToken = outcome.ok && noDiscogsToken;
            return outcome;
        };
    }
};

struct QueueFixture : ::testing::Test
{
    tiny::TempDir temp;
    juce::File library = temp.dir.getChildFile("library");
    juce::File work = temp.dir.getChildFile("work");
    juce::File drops = temp.dir.getChildFile("drops");
    FakeRunner fake;
    double clock = 1000;
    std::vector<SeparationSnapshot> finished;
    int changes = 0;

    void SetUp() override
    {
        library.createDirectory();
        work.createDirectory();
        drops.createDirectory();
        fake.workRoot = work;
    }

    std::vector<QueueReport> drained;
    FakeAnalyser analyser;

    std::unique_ptr<SeparationQueue> makeQueue(bool analysing = false)
    {
        auto queue = std::make_unique<SeparationQueue>(fake.runner(), [this] { return clock; },
                                                       analysing ? analyser.analyser() : SetAnalyser());
        queue->onChange = [this] { ++changes; };
        queue->onFinished = [this](const SeparationSnapshot& s) { finished.push_back(s); };
        queue->onDrained = [this](const QueueReport& r) { drained.push_back(r); };
        return queue;
    }

    // Every job the runner starts is released at once, until the test ends.
    void releaseAll()
    {
        releaser = std::thread([this] {
            while (!stopReleasing.load())
            {
                fake.release();
                juce::Thread::sleep(2);
            }
        });
    }
    std::atomic<bool> stopReleasing{false};
    std::thread releaser;

    void TearDown() override
    {
        stopReleasing = true;
        if (releaser.joinable())
            releaser.join();
    }

    SeparationRequest request(const juce::String& name, PlaceChoice choice = PlaceChoice::newName)
    {
        const auto input = drops.getChildFile(name);
        input.replaceWithText("audio");
        return {input, library, "space4", choice};
    }

    juce::StringArray libraryNames() const
    {
        juce::StringArray names;
        for (const auto& f : library.findChildFiles(juce::File::findFilesAndDirectories, true, "*",
                                                    juce::File::FollowSymlinks::no))
            names.add(f.getRelativePathFrom(library));
        names.sort(false);
        return names;
    }

    bool workIsEmpty() const
    {
        return work.findChildFiles(juce::File::findFilesAndDirectories, false, "*").isEmpty();
    }
};
} // namespace

TEST_F(QueueFixture, AJobGoesFromCheckingThroughItsStagesToDone)
{
    auto queue = makeQueue();
    EXPECT_EQ(queue->snapshot().state, SeparationState::idle);
    clock = 5000;
    ASSERT_TRUE(queue->add(request("Song.flac")));
    EXPECT_EQ(queue->snapshot().state, SeparationState::checking) << "before the runner says anything";
    EXPECT_EQ(queue->snapshot().startedMs, 5000);
    EXPECT_TRUE(queue->busy());

    ASSERT_TRUE(uitest::pumpUntil([&] { return queue->snapshot().stage == "download"; }));
    EXPECT_EQ(queue->snapshot().state, SeparationState::running);
    fake.release();
    ASSERT_TRUE(uitest::pumpUntil([&] { return !finished.empty(); }));

    const auto& done = queue->snapshot();
    EXPECT_EQ(done.state, SeparationState::done);
    EXPECT_EQ(done.result, library.getChildFile("Song.a3mkv"));
    EXPECT_EQ(done.result.loadFileAsString(), "separated Song.flac");
    EXPECT_FALSE(queue->busy());
    EXPECT_EQ(finished.size(), 1u);
    EXPECT_GT(changes, 3);
    EXPECT_TRUE(workIsEmpty()) << "the staging folder goes";
}

TEST_F(QueueFixture, ASecondJobWaitsAndNeverRunsBesideTheFirst)
{
    auto queue = makeQueue();
    ASSERT_TRUE(queue->add(request("A.flac")));
    ASSERT_TRUE(queue->add(request("B.flac")));
    EXPECT_FALSE(queue->add(request("A.flac"))) << "the same track runs already";
    EXPECT_FALSE(queue->add(request("B.flac"))) << "the same track waits already";
    ASSERT_TRUE(uitest::pumpUntil([&] { return queue->snapshot().stage == "download"; }));
    EXPECT_EQ(queue->snapshot().waiting, 1);
    uitest::pumpFor(50);
    EXPECT_EQ(fake.calls.load(), 1) << "B waits while A runs";

    fake.release();
    ASSERT_TRUE(uitest::pumpUntil([&] { return finished.size() == 1 && fake.calls.load() == 2; }));
    EXPECT_EQ(queue->snapshot().input.getFileName(), "B.flac");
    EXPECT_EQ(queue->snapshot().waiting, 0);
    fake.release();
    ASSERT_TRUE(uitest::pumpUntil([&] { return finished.size() == 2; }));
    EXPECT_EQ(fake.mostAtOnce.load(), 1);
    EXPECT_EQ(libraryNames(), juce::StringArray({"A.a3mkv", "B.a3mkv"}));
}

TEST_F(QueueFixture, CancelStopsTheRunnerAndLeavesNothingInTheLibrary)
{
    auto queue = makeQueue();
    ASSERT_TRUE(queue->add(request("A.flac")));
    ASSERT_TRUE(queue->add(request("B.flac")));
    ASSERT_TRUE(uitest::pumpUntil([&] { return queue->snapshot().stage == "download"; }));
    queue->cancel();
    ASSERT_TRUE(uitest::pumpUntil([&] { return !finished.empty(); }));
    EXPECT_TRUE(fake.sawStop.load()) << "the runner was told to stop";
    EXPECT_EQ(queue->snapshot().state, SeparationState::cancelled);
    EXPECT_EQ(queue->snapshot().waiting, 0) << "the waiting job is dropped too";
    uitest::pumpFor(50);
    EXPECT_EQ(fake.calls.load(), 1);
    EXPECT_TRUE(libraryNames().isEmpty()) << libraryNames().joinIntoString(", ");
    EXPECT_TRUE(workIsEmpty());
    EXPECT_FALSE(queue->busy());
}

TEST_F(QueueFixture, AFailureLeavesNothingInTheLibraryAndSaysWhy)
{
    fake.fail = true;
    auto queue = makeQueue();
    ASSERT_TRUE(queue->add(request("A.flac")));
    fake.release();
    ASSERT_TRUE(uitest::pumpUntil([&] { return !finished.empty(); }));
    EXPECT_EQ(queue->snapshot().state, SeparationState::failed);
    EXPECT_EQ(queue->snapshot().message, "the server failed");
    EXPECT_TRUE(libraryNames().isEmpty());
    EXPECT_TRUE(workIsEmpty());
}

TEST_F(QueueFixture, ACancelBeforeTheRunnerEndsKeepsTheLibraryCleanEvenIfItSucceeds)
{
    // The runner ends ok, but the stop came first: nothing is placed.
    fake.ignoresStop = true;
    auto queue = makeQueue();
    ASSERT_TRUE(queue->add(request("A.flac")));
    ASSERT_TRUE(uitest::pumpUntil([&] { return queue->snapshot().stage == "download"; }));
    queue->cancel();
    fake.release();
    ASSERT_TRUE(uitest::pumpUntil([&] { return !finished.empty(); }));
    EXPECT_EQ(queue->snapshot().state, SeparationState::cancelled);
    EXPECT_TRUE(libraryNames().isEmpty());
}

TEST_F(QueueFixture, KeepBothAndReplaceReachThePlacement)
{
    library.getChildFile("A.a3mkv").replaceWithText("old A");
    library.getChildFile("B.a3mkv").replaceWithText("old B");
    auto queue = makeQueue();
    ASSERT_TRUE(queue->add(request("A.flac", PlaceChoice::replace)));
    ASSERT_TRUE(queue->add(request("B.flac", PlaceChoice::keepBoth)));
    fake.release();
    ASSERT_TRUE(uitest::pumpUntil([&] { return finished.size() == 1 && fake.calls.load() == 2; }));
    fake.release();
    ASSERT_TRUE(uitest::pumpUntil([&] { return finished.size() == 2; }));
    EXPECT_EQ(library.getChildFile("A.a3mkv").loadFileAsString(), "separated A.flac");
    EXPECT_EQ(library.getChildFile("B.a3mkv").loadFileAsString(), "old B");
    EXPECT_EQ(library.getChildFile("B (2).a3mkv").loadFileAsString(), "separated B.flac");
    EXPECT_EQ(finished[1].result.getFileName(), "B (2).a3mkv");
}

// The window closes while a job runs: the job is stopped, its report goes nowhere.
TEST_F(QueueFixture, AQueueDestroyedWhileItsJobRunsIsSafe)
{
    bool heard = false;
    {
        auto queue = makeQueue();
        queue->onChange = [&heard] { heard = true; };
        queue->onFinished = [&heard](const SeparationSnapshot&) { heard = true; };
        ASSERT_TRUE(queue->add(request("A.flac")));
        heard = false;
        // The stages are posted, not yet delivered, when the queue goes.
        ASSERT_TRUE(uitest::pumpUntil([&] { return fake.calls.load() == 1; }));
    }
    ASSERT_TRUE(uitest::pumpUntil([&] { return fake.ended.load(); }));
    uitest::pumpFor(50);
    EXPECT_FALSE(heard) << "nothing reaches a queue that is gone";
    EXPECT_TRUE(fake.sawStop.load()) << "its job was stopped";
    EXPECT_TRUE(libraryNames().isEmpty());
}

// ---- the drop's run: analysis right after each separation, failures never stop it, one report ----

TEST_F(QueueFixture, EachSetIsAnalysedInTheLibraryRightAfterItsSeparation)
{
    auto queue = makeQueue(true);
    std::mutex orderLock;
    const auto inner = fake.runner();
    // The order the runner and the analyser ran in, in one list.
    queue = std::make_unique<SeparationQueue>(
        [&](const SeparationRequest& r, const SeparationHooks& h) {
            {
                std::lock_guard<std::mutex> guard(analyser.lock);
                analyser.order.add("separate " + r.input.getFileName());
            }
            return inner(r, h);
        },
        [this] { return clock; }, analyser.analyser());
    queue->onFinished = [this](const SeparationSnapshot& s) { finished.push_back(s); };
    queue->onDrained = [this](const QueueReport& r) { drained.push_back(r); };
    auto a = request("A.flac");
    a.folder = library.getChildFile("Techno");
    auto b = request("B.flac");
    b.folder = library.getChildFile("Techno/Deep");
    ASSERT_TRUE(queue->add(a));
    ASSERT_TRUE(queue->add(b));
    releaseAll();
    ASSERT_TRUE(uitest::pumpUntil([&] { return drained.size() == 1; }));
    EXPECT_EQ(analyser.order, juce::StringArray({"separate A.flac", "analyse Techno/A.a3mkv", "separate B.flac",
                                                 "analyse Deep/B.a3mkv"}))
        << analyser.order.joinIntoString(" | ");
    EXPECT_EQ(libraryNames(), juce::StringArray({"Techno", "Techno/A.a3mkv", "Techno/Deep", "Techno/Deep/B.a3mkv"}))
        << "the sub-folders are made";
    ASSERT_EQ(finished.size(), 2u);
    EXPECT_EQ(finished[0].state, SeparationState::done);
    EXPECT_FALSE(finished[0].notAnalysed);
    EXPECT_EQ(drained[0].finished, 2);
    EXPECT_TRUE(drained[0].problems.empty());
}

TEST_F(QueueFixture, TheBarCountsTrackNOfNAndTheAnalysisStages)
{
    auto queue = makeQueue(true);
    ASSERT_TRUE(queue->add(request("A.flac")));
    ASSERT_TRUE(queue->add(request("B.flac")));
    ASSERT_TRUE(queue->add(request("C.flac")));
    EXPECT_EQ(queue->snapshot().number, 1);
    EXPECT_EQ(queue->snapshot().total, 3);
    juce::StringArray stagesSeen;
    queue->onChange = [&] {
        if (queue->snapshot().stage.isNotEmpty())
            stagesSeen.addIfNotAlreadyThere(queue->snapshot().stage);
    };
    fake.release();
    ASSERT_TRUE(uitest::pumpUntil([&] { return finished.size() == 1 && fake.calls.load() == 2; }));
    EXPECT_EQ(queue->snapshot().number, 2);
    EXPECT_EQ(queue->snapshot().total, 3);
    EXPECT_TRUE(stagesSeen.contains("analyze") && stagesSeen.contains("finish")) << stagesSeen.joinIntoString(",");
    queue->cancel();
    ASSERT_TRUE(uitest::pumpUntil([&] { return drained.size() == 1; }));
    EXPECT_EQ(drained[0].finished, 1);
    EXPECT_EQ(drained[0].cancelled, 1);
}

TEST_F(QueueFixture, AFailedTrackNeverStopsTheQueueAndTheReportListsWhy)
{
    std::atomic<int> runs{0};
    const auto inner = fake.runner();
    SeparationQueue queue(
        [&](const SeparationRequest& r, const SeparationHooks& h) {
            auto outcome = inner(r, h);
            if (r.input.getFileName() == "B.flac")
            {
                outcome.ok = false;
                outcome.message = "Separation failed: the model crashed";
            }
            ++runs;
            return outcome;
        },
        [this] { return clock; }, analyser.analyser());
    queue.onFinished = [this](const SeparationSnapshot& s) { finished.push_back(s); };
    queue.onDrained = [this](const QueueReport& r) { drained.push_back(r); };
    ASSERT_TRUE(queue.add(request("A.flac")));
    ASSERT_TRUE(queue.add(request("B.flac")));
    ASSERT_TRUE(queue.add(request("C.flac")));
    releaseAll();
    ASSERT_TRUE(uitest::pumpUntil([&] { return drained.size() == 1; }));
    EXPECT_EQ(runs.load(), 3) << "C ran after B failed";
    EXPECT_EQ(libraryNames(), juce::StringArray({"A.a3mkv", "C.a3mkv"}));
    const auto& report = drained[0];
    EXPECT_EQ(report.finished, 2);
    EXPECT_EQ(report.failed, 1);
    ASSERT_EQ(report.problems.size(), 1u);
    EXPECT_EQ(report.problems[0].input.getFileName(), "B.flac");
    EXPECT_TRUE(report.problems[0].reason.contains("the model crashed")) << report.problems[0].reason;
    EXPECT_TRUE(report.details().contains("B.flac: Separation failed: the model crashed")) << report.details();
    EXPECT_TRUE(report.summary().startsWith("3 tracks: 2 finished, 1 failed")) << report.summary();
}

TEST_F(QueueFixture, AFailedAnalysisKeepsTheSetInTheLibraryAndListsItNotAnalysed)
{
    analyser.failFor.add("A.a3mkv");
    auto queue = makeQueue(true);
    ASSERT_TRUE(queue->add(request("A.flac")));
    ASSERT_TRUE(queue->add(request("B.flac")));
    releaseAll();
    ASSERT_TRUE(uitest::pumpUntil([&] { return drained.size() == 1; }));
    EXPECT_EQ(libraryNames(), juce::StringArray({"A.a3mkv", "B.a3mkv"})) << "the paid stems stay, in the set";
    ASSERT_EQ(finished.size(), 2u);
    EXPECT_EQ(finished[0].state, SeparationState::done);
    EXPECT_TRUE(finished[0].notAnalysed);
    EXPECT_EQ(finished[0].result, library.getChildFile("A.a3mkv"));
    EXPECT_TRUE(finished[0].message.contains("not analysed: the server is busy")) << finished[0].message;
    EXPECT_FALSE(finished[1].notAnalysed) << "B went on";
    EXPECT_EQ(drained[0].notAnalysed, 1);
    EXPECT_EQ(drained[0].finished, 1);
    ASSERT_EQ(drained[0].problems.size(), 1u);
    EXPECT_TRUE(drained[0].problems[0].notAnalysed);
    EXPECT_EQ(drained[0].problems[0].reason, "the server is busy");
}

TEST_F(QueueFixture, ASetTheEnrichStepCouldNotEnrichIsFinishedAndTheReportSaysWhy)
{
    analyser.notEnrichedFor.add("A.a3mkv");
    auto queue = makeQueue(true);
    ASSERT_TRUE(queue->add(request("A.flac")));
    ASSERT_TRUE(queue->add(request("B.flac")));
    releaseAll();
    ASSERT_TRUE(uitest::pumpUntil([&] { return drained.size() == 1; }));
    ASSERT_EQ(finished.size(), 2u);
    EXPECT_EQ(finished[0].state, SeparationState::done);
    EXPECT_FALSE(finished[0].notAnalysed);
    EXPECT_EQ(finished[0].notEnriched, "Discogs refused the token");
    EXPECT_TRUE(finished[1].notEnriched.isEmpty());
    const auto& report = drained[0];
    EXPECT_EQ(report.finished, 2) << "analysed: finished, enriched or not";
    EXPECT_EQ(report.notEnriched, 1);
    EXPECT_EQ(report.summary(), "2 tracks: 2 finished, 1 not enriched");
    ASSERT_EQ(report.problems.size(), 1u);
    EXPECT_TRUE(report.problems[0].notEnriched);
    EXPECT_TRUE(report.details().contains("A.flac: not enriched: Discogs refused the token")) << report.details();
}

// No token: nothing per set, no problem for the end report, one hint in the run's summary.
TEST_F(QueueFixture, WithoutADiscogsTokenTheRunHintsOnceAndListsNoProblem)
{
    analyser.noDiscogsToken = true;
    auto queue = makeQueue(true);
    ASSERT_TRUE(queue->add(request("A.flac")));
    ASSERT_TRUE(queue->add(request("B.flac")));
    releaseAll();
    ASSERT_TRUE(uitest::pumpUntil([&] { return drained.size() == 1; }));
    ASSERT_EQ(finished.size(), 2u);
    EXPECT_TRUE(finished[0].notEnriched.isEmpty());
    const auto& report = drained[0];
    EXPECT_EQ(report.finished, 2);
    EXPECT_EQ(report.notEnriched, 0);
    EXPECT_TRUE(report.problems.empty()) << "the end report does not open for it";
    EXPECT_TRUE(report.noDiscogsToken);
    EXPECT_EQ(report.summary(), "2 tracks: 2 finished; no Discogs token: metadata not looked up");
}

TEST_F(QueueFixture, AnAnalyseOnlyJobRunsNoSeparation)
{
    const auto set = library.getChildFile("Half.a3mkv");
    set.replaceWithText("a set without analysis");
    auto queue = makeQueue(true);
    SeparationRequest only{set, library, "space4", PlaceChoice::newName, true};
    ASSERT_TRUE(queue->add(only));
    ASSERT_TRUE(uitest::pumpUntil([&] { return drained.size() == 1; }));
    EXPECT_EQ(fake.calls.load(), 0) << "nothing is separated, nothing paid twice";
    EXPECT_EQ(analyser.order, juce::StringArray({"analyse library/Half.a3mkv"}));
    ASSERT_EQ(finished.size(), 1u);
    EXPECT_EQ(finished[0].state, SeparationState::done);
    EXPECT_EQ(finished[0].result, set);
    EXPECT_EQ(set.loadFileAsString(), "a set without analysis") << "placement leaves it where it is";
}

// A runner that put the set into the library itself (the one upload) and made its events: the analyser leaves it.
TEST_F(QueueFixture, ASetTheRunnerPlacedWithoutStemsEndsDoneStemsMissingAndIsNotAnalysedAgain)
{
    FakeAnalyser analyser;
    SeparationQueue queue(
        [this](const SeparationRequest& request, const SeparationHooks& hooks) {
            SeparationOutcome outcome;
            outcome.placed = library.getChildFile(request.input.getFileNameWithoutExtension() + ".a3mkv");
            outcome.placed.replaceWithText("stage 1");
            hooks.onPlaced(outcome.placed);
            outcome.ok = true;
            outcome.analysed = true;
            outcome.stemsMissing = "the separation failed";
            return outcome;
        },
        [this] { return clock; }, analyser.analyser());
    std::vector<juce::File> placed;
    std::vector<QueueReport> drained;
    queue.onPlaced = [&placed](const juce::File& set) { placed.push_back(set); };
    queue.onFinished = [this](const SeparationSnapshot& s) { finished.push_back(s); };
    queue.onDrained = [&drained](const QueueReport& r) { drained.push_back(r); };
    ASSERT_TRUE(queue.add({drops.getChildFile("A.flac"), library, "space4"}));
    ASSERT_TRUE(uitest::pumpUntil([&] { return !drained.empty(); }, 10000));
    ASSERT_EQ(placed.size(), 1u);
    EXPECT_EQ(placed[0], library.getChildFile("A.a3mkv"));
    ASSERT_EQ(finished.size(), 1u);
    EXPECT_EQ(finished[0].state, SeparationState::done);
    EXPECT_EQ(finished[0].result, library.getChildFile("A.a3mkv"));
    EXPECT_EQ(finished[0].stemsMissing, "the separation failed");
    EXPECT_TRUE(finished[0].message.contains("Drop the track again")) << finished[0].message;
    EXPECT_TRUE(analyser.order.isEmpty()) << "the runner made the events: no second analysis";
    EXPECT_EQ(drained[0].stemsMissing, 1);
    EXPECT_EQ(drained[0].summary(), "1 track: 0 finished, 1 stems missing");
    EXPECT_EQ(drained[0].details(), "1 track: 0 finished, 1 stems missing\nA.flac: stems missing: the separation failed");
    EXPECT_EQ(library.getChildFile("A.a3mkv").loadFileAsString(), "stage 1") << "left where the runner put it";
}

TEST(SeparationTexts, StagesInPlainWords)
{
    EXPECT_EQ(separationStageText({}), "checking the server");
    EXPECT_EQ(separationStageText("upload"), "uploading the track");
    EXPECT_EQ(separationStageText("queued"), "waiting for a GPU");
    EXPECT_EQ(separationStageText("running"), "separating on the server");
    EXPECT_EQ(separationStageText("grid"), "grid in: writing the track");
    EXPECT_EQ(separationStageText("write"), "writing the .a3mkv");
    EXPECT_EQ(separationStageText("enrich"), "looking up the metadata");
    EXPECT_EQ(separationStageText("download"), "downloading the stems");
    EXPECT_EQ(separationStageText("stems"), "adding the stems");
    EXPECT_EQ(separationStageText("events"), "making the 3D events");
    EXPECT_EQ(separationStageText("analyze"), "analysing on the server");
    EXPECT_EQ(separationStageText("finish"), "making the 3D events and hot cues");
    EXPECT_EQ(separationStageText("keep"), "keeping the paid stems");
    EXPECT_EQ(separationStageText("something new"), "something new");
}

TEST(SeparationTexts, ElapsedTime)
{
    EXPECT_EQ(elapsedText(0), "0:00");
    EXPECT_EQ(elapsedText(42999), "0:42");
    EXPECT_EQ(elapsedText(12 * 60000 + 5000), "12:05");
    EXPECT_EQ(elapsedText(3723000), "1:02:03");
    EXPECT_EQ(elapsedText(-5), "0:00");
}

TEST(SeparationTexts, FailuresInPlainWordsWithoutTheToken)
{
    const juce::String token = "sep-QueueTestToken-77";
    const auto say = [&token](const juce::String& code, const juce::String& message = "x") {
        PrepareFailure failure;
        failure.serviceCode = code;
        failure.message = message;
        return describeSeparationFailure(failure, token);
    };
    EXPECT_TRUE(say("unauthorized").contains("rejected the token")) << say("unauthorized");
    EXPECT_TRUE(say("unreachable").contains("No answer from the server"));
    EXPECT_TRUE(say("warming_up").contains("busy or still starting"));
    EXPECT_TRUE(say("busy").contains("busy or still starting"));
    EXPECT_TRUE(say("too_long").contains("20 minutes"));
    EXPECT_TRUE(say("separation_failed", "the model crashed").contains("the model crashed"));
    EXPECT_FALSE(say("internal", "echo " + token).contains(token));

    PrepareFailure local;
    local.message = "the track is 21.0 min long; the separator takes 20 min at most";
    EXPECT_TRUE(describeSeparationFailure(local, token).contains("20 min at most"));
    local.message = "plain http to 8.8.8.8: the token would travel unencrypted; use https";
    EXPECT_TRUE(describeSeparationFailure(local, token).contains("unencrypted")) << "the rule's own words";

    PrepareFailure stopped;
    stopped.stopped = true;
    stopped.message = "interrupted";
    EXPECT_TRUE(describeSeparationFailure(stopped, token).startsWith("Cancelled"));
    stopped.keptStems = juce::File("/home/u/.local/share/a3-tunes/kept/x");
    EXPECT_TRUE(describeSeparationFailure(stopped, token).contains("/home/u/.local/share/a3-tunes/kept/x"))
        << "paid stems are named";
}

// The real runner: prepare on the server path, against the simulated server.
namespace
{
const juce::String simToken = "sep-RunnerTestToken-5f3c";

struct RunnerFixture : ::testing::Test
{
    tiny::TempDir temp;
    juce::File home = temp.dir.getChildFile("home");
    juce::File library = temp.dir.getChildFile("library");
    juce::File work = temp.dir.getChildFile("work");
    juce::File input = temp.dir.getChildFile("drops/Groove.wav");
    std::unique_ptr<SimSeparationService> sim;
    separationkit::FakeClock clock;

    void SetUp() override
    {
        library.createDirectory();
        work.createDirectory();
        input.getParentDirectory().createDirectory();
        ASSERT_TRUE(testaudio::writeGrooveMix(input, 2.0, {44100.0, 2, 24, false}));
        juce::String stored, problem;
        ASSERT_TRUE(saveSeparationEndpoint(home, "https://sep.example.org", stored, problem)) << problem;
        ASSERT_TRUE(saveSeparationToken(home, {simToken}, problem)) << problem;
        sim = std::make_unique<SimSeparationService>(simToken.toStdString(), separationkit::stems(), 1 << 20);
    }

    SeparationPlace place()
    {
        SeparationPlace p;
        p.home = home;
        p.workRoot = work;
        p.makeClient = [this](const ServiceEndpoint& endpoint) -> std::unique_ptr<SeparationClient> {
            return std::make_unique<separationkit::SimClient>(*sim, endpoint, clock.timing(0));
        };
        return p;
    }

    bool workIsEmpty() const
    {
        return work.findChildFiles(juce::File::findFilesAndDirectories, true, "*").isEmpty();
    }
};
} // namespace

TEST_F(RunnerFixture, OneUploadPutsTheSetIntoTheLibraryAtTheGridThenAddsItsStems)
{
    juce::StringArray stages;
    std::vector<juce::File> placed;
    juce::StringArray stagesAtPlacing;
    std::atomic<bool> stop{false};
    SeparationHooks hooks{[&](const juce::String& s) { stages.add(s); }, [&] { return stop.load(); },
                          [&](const juce::File& set) {
                              placed.push_back(set);
                              stagesAtPlacing = stages;
                          }};
    const auto outcome = prepareRunner(place())({input, library, "space4", PlaceChoice::newName}, hooks);
    ASSERT_TRUE(outcome.ok) << outcome.message;
    EXPECT_EQ(outcome.placed, library.getChildFile("Groove.a3mkv"));
    EXPECT_TRUE(outcome.analysed) << "prepare made its events: the queue's analyser leaves it";
    EXPECT_TRUE(outcome.stemsMissing.isEmpty()) << outcome.stemsMissing;
    ASSERT_EQ(placed.size(), 1u);
    EXPECT_EQ(placed[0], outcome.placed);
    EXPECT_FALSE(stagesAtPlacing.contains("download")) << "in the library before any stem arrived";
    EXPECT_EQ(a3t::openTrack(outcome.placed).layout.audioTracks, 5);
    for (const auto& stage : {"upload", "running", "grid", "write", "download", "stems", "events"})
        EXPECT_TRUE(stages.contains(stage)) << stage << " in " << stages.joinIntoString(",").toStdString();
    EXPECT_FALSE(stages.contains("analyze")) << "no analyze job: one upload";
    EXPECT_EQ(sim->jobsCreated(), 1);
    EXPECT_EQ(sim->uploads().size(), 1u);
}

TEST_F(RunnerFixture, AJobThatFailsAfterTheGridLeavesThePlayableSetStemsMissing)
{
    sim->jobFailures = {{"separation_failed", false}};
    const auto outcome = prepareRunner(place())({input, library, "space4", PlaceChoice::newName},
                                                {[](const juce::String&) {}, [] { return false; }});
    ASSERT_TRUE(outcome.ok) << outcome.message;
    EXPECT_EQ(outcome.placed, library.getChildFile("Groove.a3mkv"));
    EXPECT_TRUE(oneupload::holdsOriginalOnly(outcome.placed));
    EXPECT_FALSE(outcome.stemsMissing.isEmpty());
    EXPECT_FALSE(outcome.stemsMissing.contains(simToken));
}

TEST_F(RunnerFixture, AnAddStemsJobAddsThemToTheSetInTheLibrary)
{
    sim->jobFailures = {{"separation_failed", false}};
    const auto first = prepareRunner(place())({input, library, "space4", PlaceChoice::newName},
                                              {[](const juce::String&) {}, [] { return false; }});
    ASSERT_TRUE(first.ok && first.stemsMissing.isNotEmpty()) << first.message;
    const auto uuid = a3t::openTrack(first.placed).data.uuid;

    SeparationRequest again{input, library, "space4", PlaceChoice::newName};
    again.addStems = true;
    std::vector<juce::File> placed;
    const auto outcome = prepareRunner(place())(
        again, {[](const juce::String&) {}, [] { return false; }, [&placed](const juce::File& f) { placed.push_back(f); }});
    ASSERT_TRUE(outcome.ok) << outcome.message;
    EXPECT_TRUE(outcome.stemsMissing.isEmpty()) << outcome.stemsMissing;
    EXPECT_EQ(outcome.placed, first.placed);
    EXPECT_TRUE(placed.empty()) << "the set is where it was";
    const auto opened = a3t::openTrack(first.placed);
    EXPECT_EQ(opened.layout.audioTracks, 5);
    EXPECT_EQ(opened.data.uuid, uuid);
    EXPECT_EQ(library.findChildFiles(juce::File::findFiles, true, "*.a3mkv").size(), 1);
}

// The analyser is the library's ANALYZE chain, its enrich step included: no Discogs token is a note, not a failure.
TEST_F(RunnerFixture, TheAnalyserRunsTheChainAndSaysWhenNoDiscogsTokenIsSet)
{
    sim->analysisJson = R"({"schema": 1, "analyzer": {"name": "a3-analyze", "version": "1"},
      "tempo": {"bpm": 120.0, "confidence": 0.9}, "beats": [0.5, 1.0], "downbeats": [0.5], "events": [], "cues": []})";
    tiny::Spec spec;
    spec.seconds = 3.0;
    const auto set = tiny::write(library, "Set", spec);
    auto p = place();
    p.enrich.enabled = true;
    p.enrich.home = home;
    p.enrich.wait = [](int) {}; // no token: nothing is asked, so no transport is made
    const auto outcome = analyzeRunner(p)(set, {[](const juce::String&) {}, [] { return false; }});
    ASSERT_TRUE(outcome.ok) << outcome.message;
    EXPECT_TRUE(outcome.notEnriched.isEmpty()) << "no token is no fault of the set: " << outcome.notEnriched;
    EXPECT_TRUE(outcome.noDiscogsToken);
}

// A redropped set that holds its stems and analysis but no 3D event: the analyser makes them and says so.
TEST_F(RunnerFixture, TheAnalyserMakesTheEventsOfAnAnalysedSetThatHasNoneAndSaysSo)
{
    tiny::Spec spec;
    spec.seconds = 20.0;
    spec.bpm = 240.0;
    spec.firstBeat = 0.5;
    const auto set = tiny::write(library, "Set", spec);
    const auto parsed = analyze::parse(juce::String(R"({"schema": 1, "analyzer": {"name": "a3-analyze", "version": "1"},
      "tempo": {"bpm": 240.0, "confidence": 0.9}, "beats": [0.5, 0.75, 1.0, 1.25], "downbeats": [0.5, 1.5, 2.5],
      "events": [{"kind": "drop", "start": 10.5, "end": 14.5, "start_bar": 10, "end_bar": 14, "confidence": 0.95}]})"));
    ASSERT_TRUE(std::holds_alternative<analyze::Result>(parsed));
    ASSERT_EQ(analyzestore::store(set, std::get<analyze::Result>(parsed)), juce::String());
    const auto outcome = analyzeRunner(place())(set, {[](const juce::String&) {}, [] { return false; }});
    ASSERT_TRUE(outcome.ok) << outcome.message;
    EXPECT_EQ(outcome.message, "events added");
    EXPECT_FALSE(a3t::openTrackWithSidecar(set).data.events.empty());

    const auto again = analyzeRunner(place())(set, {[](const juce::String&) {}, [] { return false; }});
    ASSERT_TRUE(again.ok) << again.message;
    EXPECT_EQ(again.message, "skipped, events present");
}

TEST_F(RunnerFixture, TheStopDeletesTheServersJob)
{
    std::atomic<bool> stop{false};
    sim->before = [&stop](const SimRequest& request, int) -> std::optional<SimResponse> {
        if (request.method == "GET" && request.path.rfind("/v1/jobs/", 0) == 0
            && request.path.find("/stems/") == std::string::npos)
            stop = true;
        return std::nullopt;
    };
    const auto outcome = prepareRunner(place())({input, library, "space4", PlaceChoice::newName},
                                                {[](const juce::String&) {}, [&] { return stop.load(); }});
    EXPECT_FALSE(outcome.ok) << "stopped before the grid: nothing in the library";
    EXPECT_TRUE(outcome.stopped);
    EXPECT_TRUE(library.findChildFiles(juce::File::findFilesAndDirectories, true, "*").isEmpty());
    EXPECT_TRUE(outcome.message.startsWith("Cancelled")) << outcome.message;
    EXPECT_EQ(sim->deletedJobs().size(), 1u);
    EXPECT_EQ(sim->requests().back().method, "DELETE");
}

TEST_F(RunnerFixture, ARejectedTokenIsSaidPlainlyAndNeverShown)
{
    const juce::String wrong = "sep-WrongTokenForRunner-12";
    auto p = place();
    p.environment.set(separationTokenEnvironmentKey, wrong);
    const auto outcome = prepareRunner(p)({input, library, "space4", PlaceChoice::newName},
                                          {[](const juce::String&) {}, [] { return false; }});
    EXPECT_FALSE(outcome.ok);
    EXPECT_TRUE(outcome.message.contains("rejected the token")) << outcome.message;
    EXPECT_FALSE(outcome.message.contains(wrong));
    EXPECT_FALSE(outcome.message.contains(simToken));
    EXPECT_EQ(sim->jobsCreated(), 0);
}

TEST_F(RunnerFixture, ABusyServerIsSaidPlainly)
{
    sim->before = [](const SimRequest& request, int) -> std::optional<SimResponse> {
        if (request.path == "/v1/info")
            return simError(429, "busy", true);
        return std::nullopt;
    };
    const auto outcome = prepareRunner(place())({input, library, "space4", PlaceChoice::newName},
                                                {[](const juce::String&) {}, [] { return false; }});
    EXPECT_FALSE(outcome.ok);
    EXPECT_TRUE(outcome.message.contains("busy or still starting")) << outcome.message;
}

TEST_F(RunnerFixture, NoTokenStopsBeforeAnyRequest)
{
    ASSERT_TRUE(separationTokenFile(home).deleteFile());
    const auto outcome = prepareRunner(place())({input, library, "space4", PlaceChoice::newName},
                                                {[](const juce::String&) {}, [] { return false; }});
    EXPECT_FALSE(outcome.ok);
    EXPECT_TRUE(outcome.message.isNotEmpty());
    EXPECT_TRUE(sim->requests().empty());
}

// The whole job through the queue: the set lands in the library at the grid, nothing else does but its sidecar.
TEST_F(RunnerFixture, TheQueueWithTheRealRunnerPutsTheTrackIntoTheLibrary)
{
    SeparationQueue queue(prepareRunner(place()));
    std::vector<SeparationSnapshot> finished;
    std::vector<juce::File> placed;
    queue.onPlaced = [&placed](const juce::File& set) { placed.push_back(set); };
    queue.onFinished = [&finished](const SeparationSnapshot& s) { finished.push_back(s); };
    ASSERT_TRUE(queue.add({input, library, "space4", PlaceChoice::newName}));
    ASSERT_TRUE(uitest::pumpUntil([&] { return !finished.empty(); }, 60000));
    ASSERT_EQ(finished[0].state, SeparationState::done) << finished[0].message;
    EXPECT_EQ(finished[0].result, library.getChildFile("Groove.a3mkv"));
    EXPECT_TRUE(finished[0].result.existsAsFile());
    EXPECT_TRUE(finished[0].stemsMissing.isEmpty()) << finished[0].stemsMissing;
    EXPECT_EQ(placed, std::vector<juce::File>{finished[0].result}) << "heard once, while the job ran";
    EXPECT_TRUE(workIsEmpty());
    EXPECT_EQ(library.findChildFiles(juce::File::findFiles, true, "*.a3mkv").size(), 1);
    EXPECT_EQ(library.findChildFiles(juce::File::findDirectories, true, "*").size(), 0);
}

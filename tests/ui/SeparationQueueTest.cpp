// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
// The separation job without a window: its states, one job at a time, the queue, cancel, the
// library folder after a failure, a queue destroyed while its job runs; then the real runner
// (prepare on the server path) against the simulated server.
#include "ui/SeparationQueue.h"
#include "MessagePump.h"
#include "SeparationTestKit.h"
#include "TinyA3mkv.h"

#include <SeparationServer.h>
#include <SeparationToken.h>

#include <gtest/gtest.h>

#include <atomic>
#include <condition_variable>
#include <mutex>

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

    std::unique_ptr<SeparationQueue> makeQueue()
    {
        auto queue = std::make_unique<SeparationQueue>(fake.runner(), [this] { return clock; });
        queue->onChange = [this] { ++changes; };
        queue->onFinished = [this](const SeparationSnapshot& s) { finished.push_back(s); };
        return queue;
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

TEST(SeparationTexts, StagesInPlainWords)
{
    EXPECT_EQ(separationStageText({}), "checking the server");
    EXPECT_EQ(separationStageText("upload"), "uploading the track");
    EXPECT_EQ(separationStageText("queued"), "waiting for a GPU");
    EXPECT_EQ(separationStageText("running"), "separating on the server");
    EXPECT_EQ(separationStageText("download"), "downloading the stems");
    EXPECT_EQ(separationStageText("analysis"), "analysing tempo and sections");
    EXPECT_EQ(separationStageText("waveform"), "drawing the waveform");
    EXPECT_EQ(separationStageText("events"), "preparing the events");
    EXPECT_EQ(separationStageText("write"), "writing the .a3mkv");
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

TEST_F(RunnerFixture, PrepareRunsOnTheServerPathIntoAStagingFolder)
{
    juce::StringArray stages;
    std::atomic<bool> stop{false};
    const auto outcome = prepareRunner(place())({input, library, "space4", PlaceChoice::newName},
                                                {[&](const juce::String& s) { stages.add(s); }, [&] { return stop.load(); }});
    ASSERT_TRUE(outcome.ok) << outcome.message;
    EXPECT_TRUE(outcome.staged.existsAsFile());
    EXPECT_TRUE(outcome.staged.isAChildOf(work)) << "staged outside the library";
    EXPECT_EQ(outcome.staged.getFileName(), "Groove.a3mkv");
    EXPECT_TRUE(library.findChildFiles(juce::File::findFilesAndDirectories, true, "*").isEmpty());
    for (const auto& stage : {"upload", "running", "download", "analysis", "events", "write"})
        EXPECT_TRUE(stages.contains(stage)) << stage << " in " << stages.joinIntoString(",").toStdString();
    EXPECT_EQ(sim->jobsCreated(), 1);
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
    EXPECT_FALSE(outcome.ok);
    EXPECT_TRUE(outcome.stopped);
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

// The whole job through the queue: the server's file lands in the library, nothing else does.
TEST_F(RunnerFixture, TheQueueWithTheRealRunnerPutsTheTrackIntoTheLibrary)
{
    SeparationQueue queue(prepareRunner(place()));
    std::vector<SeparationSnapshot> finished;
    queue.onFinished = [&finished](const SeparationSnapshot& s) { finished.push_back(s); };
    ASSERT_TRUE(queue.add({input, library, "space4", PlaceChoice::newName}));
    ASSERT_TRUE(uitest::pumpUntil([&] { return !finished.empty(); }, 60000));
    ASSERT_EQ(finished[0].state, SeparationState::done) << finished[0].message;
    EXPECT_EQ(finished[0].result, library.getChildFile("Groove.a3mkv"));
    EXPECT_TRUE(finished[0].result.existsAsFile());
    EXPECT_TRUE(workIsEmpty());
    const auto all = library.findChildFiles(juce::File::findFilesAndDirectories, true, "*");
    EXPECT_EQ(all.size(), 1);
}

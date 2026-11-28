// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "FakeToolRunner.h"
#include "PreparedEvents.h"

#include <gtest/gtest.h>

namespace
{
const char* oneOrbit = R"({"version": 1, "events": [
 {"stem": 1, "beat": 64.0, "shape": "orbit", "bars": 4, "reversed": false, "seed": 123, "active": true, "origin": "prepared"}
]})";

struct EventsFixture : ::testing::Test
{
    juce::TemporaryFile temp;
    juce::File root;
    EventsJob job;
    FakeToolRunner runner;

    void SetUp() override
    {
        root = temp.getFile();
        ASSERT_TRUE(root.createDirectory().wasOk());
        job.labels = {"low", "tops", "music", "vocals"};
        for (int s = 0; s < 4; ++s)
        {
            job.stems[(size_t)s] = root.getChildFile(juce::String(s + 1) + " - " + job.labels[(size_t)s] + ".flac");
            ASSERT_TRUE(job.stems[(size_t)s].replaceWithText("stem " + juce::String(s + 1)));
        }
        job.grid.bpm = 120.0;
        job.grid.firstBeat = 0.25;
        job.workDir = root.getChildFile("work");
        ASSERT_TRUE(job.workDir.createDirectory().wasOk());
        job.tool = juce::File("/opt/tools/stemdeck-prepare-events");
        job.ffmpeg = juce::File("/opt/bin/ffmpeg");
    }
    void TearDown() override { root.deleteRecursively(); }

    // Writes `json` where the tool writes the set's events: beside its first stem.
    void answerWithEventsFile(const juce::String& json)
    {
        runner.handler = [json](const FakeToolRunner::Call& call) {
            auto library = juce::File(call.args[0]);
            library.getChildFile("track - 1 - low.a3events.json").replaceWithText(json);
            ToolResult r;
            r.exitCode = 0;
            r.out = "track: wrote track - 1 - low.a3events.json (0 hand kept, 1 prepared)\n";
            return r;
        };
    }
};
} // namespace

TEST_F(EventsFixture, TheToolGetsOneSetAndItsGrid)
{
    juce::Array<juce::File> seen;
    juce::String cacheText;
    runner.handler = [&](const FakeToolRunner::Call& call) {
        seen = juce::File(call.args[0]).findChildFiles(juce::File::findFiles, false, "*.flac");
        cacheText = juce::File(call.args[call.args.indexOf("--cache") + 1]).loadFileAsString();
        ToolResult r;
        r.exitCode = 0;
        return r;
    };
    auto result = prepareEvents(job, runner);
    ASSERT_TRUE(result.ok) << result.error;

    ASSERT_EQ(runner.calls.size(), 1u);
    const auto& call = runner.calls[0];
    EXPECT_EQ(call.exe, job.tool);
    EXPECT_EQ(call.args[call.args.indexOf("--ffmpeg") + 1], job.ffmpeg.getFullPathName());
    EXPECT_EQ(call.environment.size(), 0) << "the event tool needs no credentials";

    seen.sort();
    ASSERT_EQ(seen.size(), 4);
    EXPECT_EQ(seen[0].getFileName(), "track - 1 - low.flac");
    EXPECT_EQ(seen[3].getFileName(), "track - 4 - vocals.flac");
    EXPECT_TRUE(cacheText.contains("bpm=\"120")) << cacheText;
    EXPECT_TRUE(cacheText.contains("firstBeat=\"0.25")) << cacheText;
}

TEST_F(EventsFixture, ReadsTheEventsTheRulesWrote)
{
    answerWithEventsFile(oneOrbit);
    auto result = prepareEvents(job, runner);
    ASSERT_TRUE(result.ok) << result.error;
    ASSERT_EQ(result.events.size(), 1u);
    EXPECT_EQ(result.events[0].stem, 1);
    EXPECT_EQ(result.events[0].beat, 64.0);
    EXPECT_EQ(result.events[0].shape, a3t::Shape::orbit);
    EXPECT_EQ(result.events[0].origin, a3t::Origin::prepared);
    EXPECT_EQ(result.events[0].seed, 123u);
}

TEST_F(EventsFixture, NoEventsFileIsNoEvents)
{
    runner.scripted.push_back({0, "track: nothing to prepare\n", {}, false});
    auto result = prepareEvents(job, runner);
    ASSERT_TRUE(result.ok) << result.error;
    EXPECT_TRUE(result.events.empty());
}

TEST_F(EventsFixture, ASkippedSetFails)
{
    runner.scripted.push_back({0, "skipped track: no grid (not analysed in the app yet, or the file changed since)\n", {}, false});
    auto result = prepareEvents(job, runner);
    EXPECT_FALSE(result.ok);
    EXPECT_TRUE(result.error.contains("skipped track: no grid")) << result.error;
}

TEST_F(EventsFixture, AFailingToolFailsWithWhatItSaid)
{
    runner.scripted.push_back({1, {}, "Traceback: boom\n", false});
    auto result = prepareEvents(job, runner);
    EXPECT_FALSE(result.ok);
    EXPECT_TRUE(result.error.contains("stemdeck-prepare-events")) << result.error;
    EXPECT_TRUE(result.error.contains("boom")) << result.error;
}

TEST_F(EventsFixture, AMalformedEventsFileFails)
{
    answerWithEventsFile(R"({"version": 1, "events": [{"stem": 9, "beat": "x"}]})");
    auto result = prepareEvents(job, runner);
    EXPECT_FALSE(result.ok);
    EXPECT_TRUE(result.error.contains("event")) << result.error;
}

// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "PreparedEvents.h"
#include "PrepareEvents.h"
#include "TestAudio.h"

#include <gtest/gtest.h>

#include <algorithm>

namespace
{
constexpr double grooveSeconds = 20.0;

struct EventsFixture : ::testing::Test
{
    juce::TemporaryFile temp;
    juce::File root;
    EventsJob job;

    void SetUp() override
    {
        root = temp.getFile();
        ASSERT_TRUE(root.createDirectory().wasOk());
        job.labels = {"low", "tops", "music", "vocals"};
        for (int s = 0; s < 4; ++s)
        {
            job.stems[(size_t)s] = root.getChildFile("My Track - " + juce::String(s + 1) + " - " + job.labels[(size_t)s] + ".flac");
            ASSERT_TRUE(testaudio::writeGrooveStem(job.stems[(size_t)s], s, grooveSeconds));
        }
        job.grid.bpm = 120.0;
        job.grid.firstBeat = 0.25;
    }
    void TearDown() override { root.deleteRecursively(); }

    // What a3-analysis gives for these stems, named as StemDeck's tool named the set Tunes handed it:
    // the seeds come from that name, so it keeps every event Tunes wrote before byte for byte.
    std::vector<a3t::Event> expectedEvents(eventrules::RuleSet rules) const
    {
        StemSet set;
        set.name = "track";
        for (size_t s = 0; s < job.stems.size(); ++s)
        {
            set.files[s] = job.stems[s];
            set.stemNames[s] = job.labels[s];
        }
        juce::AudioFormatManager formats;
        formats.registerBasicFormats();
        prepareevents::Options options;
        options.rules = rules;
        options.storeLevels = false;
        const auto prepared = prepareevents::prepareShots(set, job.grid, "track - 1 - low", {}, options, formats);
        std::vector<a3t::Event> events;
        for (const auto& shot : prepared.shots)
            events.push_back(prepareevents::toA3tEvent(shot));
        a3t::sortEvents(events);
        return events;
    }
};
} // namespace

TEST_F(EventsFixture, TheEventsAreTheV3RulesOnTheStemsAndTheGrid)
{
    auto result = prepareEvents(job);
    ASSERT_TRUE(result.ok) << result.error;
    ASSERT_FALSE(result.events.empty()) << "the groove moves something";
    EXPECT_EQ(result.events, expectedEvents(eventrules::RuleSet::v3));
    EXPECT_NE(result.events, expectedEvents(eventrules::RuleSet::v2)) << "the rule set is v3, StemDeck's default";
}

TEST_F(EventsFixture, EveryEventIsAnActivePreparedShot)
{
    auto result = prepareEvents(job);
    ASSERT_TRUE(result.ok) << result.error;
    for (const auto& event : result.events)
    {
        EXPECT_EQ(event.type, a3t::EventType::shot);
        EXPECT_EQ(event.origin, a3t::Origin::prepared);
        EXPECT_TRUE(event.active);
        if (event.shape == a3t::Shape::orbit)
            EXPECT_DOUBLE_EQ(a3t::lengthInBeats(event.speed), event.bars * 4.0) << "the rules' orbit laps once in its bars";
    }
}

TEST_F(EventsFixture, TheEventsComeInTheFormatsOrder)
{
    auto result = prepareEvents(job);
    ASSERT_TRUE(result.ok) << result.error;
    auto sorted = result.events;
    a3t::sortEvents(sorted);
    EXPECT_EQ(result.events, sorted);
}

TEST_F(EventsFixture, TheSeedsFollowTheFirstStemsLabel)
{
    auto low = prepareEvents(job);
    job.labels[0] = "drums";
    auto drums = prepareEvents(job);
    ASSERT_TRUE(low.ok && drums.ok);
    ASSERT_EQ(low.events.size(), drums.events.size());
    ASSERT_FALSE(low.events.empty());
    EXPECT_NE(low.events[0].seed, drums.events[0].seed) << "seeds are named \"track - 1 - <label>\"";
}

TEST_F(EventsFixture, SilentStemsGiveNoEventsAndNoFailure)
{
    for (const auto& stem : job.stems)
        ASSERT_TRUE(testaudio::write(stem, grooveSeconds, {}, [](int, juce::int64) { return 0.0f; }));
    auto result = prepareEvents(job);
    ASSERT_TRUE(result.ok) << result.error;
    EXPECT_TRUE(result.events.empty());
}

TEST_F(EventsFixture, NoGridFails)
{
    job.grid.bpm = 0.0;
    auto result = prepareEvents(job);
    EXPECT_FALSE(result.ok);
    EXPECT_TRUE(result.error.contains("no grid")) << result.error;
}

TEST_F(EventsFixture, AStemThatIsNotAudioFailsWithItsName)
{
    ASSERT_TRUE(job.stems[2].replaceWithText("not audio"));
    auto result = prepareEvents(job);
    EXPECT_FALSE(result.ok);
    EXPECT_TRUE(result.error.contains("My Track - 3 - music.flac")) << result.error;
}

TEST_F(EventsFixture, AnAbortStopsItAsInterrupted)
{
    EventsProgress progress;
    int asked = 0;
    progress.shouldAbort = [&asked] { return ++asked > 1; };
    auto result = prepareEvents(job, progress);
    EXPECT_FALSE(result.ok);
    EXPECT_TRUE(result.events.empty());
    EXPECT_TRUE(result.error.contains("interrupted")) << result.error;
}

TEST_F(EventsFixture, TheStagesAreAnnouncedInOrder)
{
    EventsProgress progress;
    juce::StringArray stages;
    progress.onStage = [&stages](const juce::String& stage) { stages.add(stage); };
    ASSERT_TRUE(prepareEvents(job, progress).ok);
    EXPECT_EQ(stages.joinIntoString(","), "levels,bars,rules");
}

TEST_F(EventsFixture, NothingIsWrittenBesideTheStems)
{
    ASSERT_TRUE(prepareEvents(job).ok);
    const auto files = root.findChildFiles(juce::File::findFilesAndDirectories, true, "*");
    EXPECT_EQ(files.size(), 4) << "no levels cache, no events file, no library";
}

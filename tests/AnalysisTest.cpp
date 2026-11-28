// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "Analysis.h"
#include "TestAudio.h"

#include <gtest/gtest.h>

namespace
{
const std::array<juce::String, 4> labels{"low", "tops", "music", "vocals"};

struct AnalysisFixture : ::testing::Test
{
    juce::TemporaryFile temp;
    juce::File root;
    std::array<juce::File, 4> stems;

    void SetUp() override
    {
        root = temp.getFile();
        ASSERT_TRUE(root.createDirectory().wasOk());
        for (int s = 0; s < 4; ++s)
            stems[(size_t)s] = root.getChildFile(juce::String(s + 1) + " - " + labels[(size_t)s] + ".flac");
    }
    void TearDown() override { root.deleteRecursively(); }
};
} // namespace

TEST_F(AnalysisFixture, AGrooveGivesItsTempoAndOneFeatureFrameABeat)
{
    for (int s = 0; s < 4; ++s)
        ASSERT_TRUE(testaudio::writeGrooveStem(stems[(size_t)s], s, 20.0));

    auto result = runAnalysis(stems, labels);
    ASSERT_TRUE(result.ok) << result.error;
    EXPECT_NEAR(result.grid.bpm, 120.0, 0.5);
    EXPECT_NEAR(result.sections.hopSeconds, 0.5, 0.01);
    EXPECT_GT(result.sections.frames(), 30);
    EXPECT_EQ(result.sections.rms.size(), result.sections.onsets.size());
    EXPECT_EQ(a3t::sectionFeaturesShape(result.sections), "");
}

TEST_F(AnalysisFixture, SilenceHasNoGridAndFails)
{
    for (auto& stem : stems)
        ASSERT_TRUE(testaudio::write(stem, 20.0, {}, [](int, juce::int64) { return 0.0f; }));

    auto result = runAnalysis(stems, labels);
    EXPECT_FALSE(result.ok);
    EXPECT_TRUE(result.error.contains("no beat grid")) << result.error;
}

TEST_F(AnalysisFixture, AnUnreadableStemFails)
{
    for (int s = 0; s < 4; ++s)
        ASSERT_TRUE(testaudio::writeGrooveStem(stems[(size_t)s], s, 5.0));
    ASSERT_TRUE(stems[2].replaceWithText("not audio"));

    auto result = runAnalysis(stems, labels);
    EXPECT_FALSE(result.ok);
    EXPECT_TRUE(result.error.isNotEmpty());
}

TEST(SectionFeaturesConversion, FramesBecomeFrameMajorArrays)
{
    sections::Features features;
    features.startSeconds = 0.25;
    features.hopSeconds = 0.5;
    sections::Frame a, b;
    a.rms = {1, 2, 3, 4};
    a.onsets = {5, 6, 7, 8};
    b.rms = {9, 10, 11, 12};
    b.onsets = {13, 14, 15, 16};
    features.frames = {a, b};

    auto converted = toSectionFeatures(features);
    EXPECT_EQ(converted.startSeconds, 0.25);
    EXPECT_EQ(converted.hopSeconds, 0.5);
    EXPECT_EQ(converted.rms, (std::vector<float>{1, 2, 3, 4, 9, 10, 11, 12}));
    EXPECT_EQ(converted.onsets, (std::vector<float>{5, 6, 7, 8, 13, 14, 15, 16}));
}

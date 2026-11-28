// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "InputAudio.h"
#include "Separator.h"
#include "TestAudio.h"
#include "WaveformPeaks.h"

#include <gtest/gtest.h>

namespace
{
struct TempDir : ::testing::Test
{
    juce::TemporaryFile temp;
    juce::File root;
    void SetUp() override { root = temp.getFile(); ASSERT_TRUE(root.createDirectory().wasOk()); }
    void TearDown() override { root.deleteRecursively(); }
};
} // namespace

using WaveformPeaks = TempDir;
using InputAudio = TempDir;

TEST_F(WaveformPeaks, PeaksOfASineMatchItsAmplitudePerTrack)
{
    std::array<juce::File, 5> files;
    for (int t = 0; t < 5; ++t)
    {
        files[(size_t)t] = root.getChildFile("t" + juce::String(t) + ".flac");
        ASSERT_TRUE(testaudio::writeSine(files[(size_t)t], 1.0, 0.1f * (float)(t + 1)));
    }

    juce::String problem;
    auto waveform = computeWaveform(files, defaultColumnsPerSecond, problem);
    ASSERT_TRUE(waveform.has_value()) << problem;
    EXPECT_EQ(waveform->tracks, 5);
    EXPECT_EQ(waveform->columnsPerSecond, 150);
    ASSERT_EQ(waveform->columns(), 150);
    ASSERT_EQ(waveform->peaks.size(), (size_t)(5 * 150 * 2));

    for (int t = 0; t < 5; ++t)
    {
        const auto amplitude = 0.1 * (t + 1);
        for (int c = 0; c < 150; ++c)
        {
            const auto at = (size_t)((t * 150 + c) * 2);
            EXPECT_NEAR(waveform->peaks[at] / 127.0, -amplitude, 1.0 / 127.0) << "track " << t << " column " << c;
            EXPECT_NEAR(waveform->peaks[at + 1] / 127.0, amplitude, 1.0 / 127.0) << "track " << t << " column " << c;
        }
    }
}

TEST_F(WaveformPeaks, ColumnsAreTheLengthRoundedUp)
{
    std::array<juce::File, 5> files;
    for (int t = 0; t < 5; ++t)
    {
        files[(size_t)t] = root.getChildFile("t" + juce::String(t) + ".flac");
        ASSERT_TRUE(testaudio::writeSine(files[(size_t)t], 1.01, 0.5f));
    }
    juce::String problem;
    auto waveform = computeWaveform(files, 150, problem);
    ASSERT_TRUE(waveform.has_value()) << problem;
    EXPECT_EQ(waveform->columns(), 152); // ceil(1.01 x 150) = ceil(151.5)
}

TEST_F(WaveformPeaks, AnOriginalAtAnotherRateGivesTheSameColumns)
{
    std::array<juce::File, 5> files;
    files[0] = root.getChildFile("original.wav");
    ASSERT_TRUE(testaudio::writeSine(files[0], 1.0, 0.5f, {48000.0, 1, 16, false}));
    for (int t = 1; t < 5; ++t)
    {
        files[(size_t)t] = root.getChildFile("t" + juce::String(t) + ".flac");
        ASSERT_TRUE(testaudio::writeSine(files[(size_t)t], 1.0, 0.25f));
    }
    juce::String problem;
    auto waveform = computeWaveform(files, 150, problem);
    ASSERT_TRUE(waveform.has_value()) << problem;
    ASSERT_EQ(waveform->columns(), 150);
    EXPECT_NEAR(waveform->peaks[149 * 2 + 1] / 127.0, 0.5, 1.0 / 127.0); // track 0's last column
}

TEST_F(WaveformPeaks, AnUnreadableFileIsNamed)
{
    std::array<juce::File, 5> files;
    for (int t = 0; t < 5; ++t)
    {
        files[(size_t)t] = root.getChildFile("t" + juce::String(t) + ".flac");
        ASSERT_TRUE(testaudio::writeSine(files[(size_t)t], 1.0, 0.5f));
    }
    files[3] = root.getChildFile("missing.flac");
    juce::String problem;
    EXPECT_FALSE(computeWaveform(files, 150, problem).has_value());
    EXPECT_TRUE(problem.contains("missing.flac")) << problem;
}

TEST_F(InputAudio, WavAiffAndFlacOpen)
{
    auto wav = root.getChildFile("a.wav");
    auto flac = root.getChildFile("a.flac");
    ASSERT_TRUE(testaudio::writeSine(wav, 0.5, 0.5f, {48000.0, 1, 16, false}));
    ASSERT_TRUE(testaudio::writeSine(flac, 0.5, 0.5f));
    juce::String problem;
    EXPECT_NE(openInputAudio(wav, problem), nullptr) << problem;
    EXPECT_NE(openInputAudio(flac, problem), nullptr) << problem;
}

TEST_F(InputAudio, OtherFormatsAreRefusedByName)
{
    auto mp3 = root.getChildFile("song.mp3");
    ASSERT_TRUE(mp3.replaceWithText("not really audio"));
    juce::String problem;
    EXPECT_EQ(openInputAudio(mp3, problem), nullptr);
    EXPECT_TRUE(problem.contains(".mp3")) << problem;
    EXPECT_TRUE(problem.contains("WAV, AIFF or FLAC")) << problem;
}

TEST_F(InputAudio, TheCostEstimateRefusesWhatPrepareCannotRead)
{
    auto ogg = root.getChildFile("song.ogg");
    ASSERT_TRUE(ogg.replaceWithText("OggS"));
    juce::String problem;
    EXPECT_FALSE(estimateCost(ogg, "space4", problem).has_value());
    EXPECT_TRUE(problem.contains(".ogg")) << problem;
    EXPECT_TRUE(problem.contains("WAV, AIFF or FLAC")) << problem;
}

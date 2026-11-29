// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "ui/TrackAudio.h"
#include "TinyA3mkv.h"

#include <gtest/gtest.h>

#include <fstream>
#include <iostream>

namespace
{
// Resident memory of this process in kB (Linux), 0 when unknown.
long residentKb()
{
    std::ifstream status("/proc/self/status");
    std::string key;
    while (status >> key)
    {
        if (key == "VmRSS:")
        {
            long kb = 0;
            status >> kb;
            return kb;
        }
        status.ignore(1 << 12, '\n');
    }
    return 0;
}
} // namespace

TEST(TrackAudio, DecodesAFileSampleExact)
{
    tiny::TempDir temp;
    tiny::Spec spec;
    spec.seconds = 1.5;
    const auto file = tiny::write(temp.dir, "sines", spec);
    const std::atomic<bool> cancel{false};
    juce::String error;

    const auto audio = decodeTrackAudio(file, 2, cancel, error);
    ASSERT_NE(audio, nullptr) << error;
    EXPECT_EQ(audio->sampleRate, 44100);
    ASSERT_EQ(audio->frames, (juce::int64)(1.5 * 44100));
    ASSERT_EQ(audio->channels.size(), 2u);
    constexpr float oneLsbOf24Bit = 1.0f / (1 << 23);
    for (int c = 0; c < 2; ++c)
    {
        ASSERT_EQ((juce::int64)audio->channels[(size_t)c].size(), audio->frames);
        for (juce::int64 i = 0; i < 100; ++i)
        {
            EXPECT_NEAR(audio->channels[(size_t)c][(size_t)i], tiny::sample(2, c, i), oneLsbOf24Bit) << i;
            const auto last = audio->frames - 1 - i;
            EXPECT_NEAR(audio->channels[(size_t)c][(size_t)last], tiny::sample(2, c, last), oneLsbOf24Bit) << last;
        }
    }
}

TEST(TrackAudio, RefusesATrackOverTheCap)
{
    const auto stereoFrames = previewBudgetBytes / (2 * (juce::int64)sizeof(float));
    EXPECT_TRUE(fitsAllowance(0, 2, previewBudgetBytes));
    EXPECT_TRUE(fitsAllowance(stereoFrames, 2, previewBudgetBytes));
    EXPECT_FALSE(fitsAllowance(stereoFrames + 1, 2, previewBudgetBytes));
    EXPECT_TRUE(fitsAllowance(stereoFrames * 2, 1, previewBudgetBytes)) << "mono takes half";
    EXPECT_FALSE(fitsAllowance(-1, 2, previewBudgetBytes));
    EXPECT_FALSE(fitsAllowance((juce::int64)6 * 3600 * editorSampleRate, 2, previewBudgetBytes));
}

TEST(TrackAudio, ASetIsDecodedWithinOneBudget)
{
    tiny::TempDir temp;
    tiny::Spec spec;
    spec.seconds = 0.5;
    const auto file = tiny::write(temp.dir, "set", spec);
    const std::atomic<bool> cancel{false};
    juce::String error;
    std::vector<int> progress;

    const auto set = decodeTrackSet(file, {1, 2, 3, 4}, cancel, error,
                                    [&progress](int done, int) { progress.push_back(done); });
    ASSERT_EQ(set.size(), 4u) << error;
    EXPECT_EQ(progress, (std::vector<int>{0, 1, 2, 3}));
    EXPECT_EQ(set[2]->frames, (juce::int64)(0.5 * 44100));

    const auto oneTrack = previewBytes((juce::int64)(0.5 * 44100), 2, 1);
    EXPECT_TRUE(decodeTrackSet(file, {1, 2, 3}, cancel, error, {}, oneTrack * 2 + 100).empty());
    EXPECT_TRUE(error.contains("too long for the preview in this version")) << error;
    EXPECT_EQ(decodeTrackSet(file, {1, 2}, cancel, error, {}, oneTrack * 2).size(), 2u) << error;
}

TEST(TrackAudio, CancelReturnsNull)
{
    tiny::TempDir temp;
    const auto file = tiny::write(temp.dir, "cancelled");
    const std::atomic<bool> cancel{true};
    juce::String error;
    EXPECT_EQ(decodeTrackAudio(file, 1, cancel, error), nullptr);
}

TEST(TrackAudio, AMissingTrackIsAnError)
{
    tiny::TempDir temp;
    tiny::Spec spec;
    spec.stems = 2;
    const auto file = tiny::write(temp.dir, "two", spec);
    const std::atomic<bool> cancel{false};
    juce::String error;
    EXPECT_EQ(decodeTrackAudio(file, 3, cancel, error), nullptr);
    EXPECT_FALSE(error.isEmpty());
    EXPECT_EQ(decodeTrackAudio(temp.dir.getChildFile("absent.a3mkv"), 0, cancel, error), nullptr);
}

// A one-off look at the real library: one stem's decode time and memory.
TEST(TrackAudio, DecodesAStemOfTheRealLibrary)
{
    auto files = tiny::realLibrary().findChildFiles(juce::File::findFiles, true, "*.a3mkv");
    if (files.isEmpty())
        GTEST_SKIP() << tiny::realLibrary().getFullPathName() << " is absent";
    files.sort();
    const std::atomic<bool> cancel{false};
    juce::String error;
    const auto before = residentKb();
    const auto started = juce::Time::getMillisecondCounterHiRes();
    const auto audio = decodeTrackAudio(files[0], 1, cancel, error);
    const auto ms = juce::Time::getMillisecondCounterHiRes() - started;
    ASSERT_NE(audio, nullptr) << error;
    const auto seconds = (double)audio->frames / audio->sampleRate;
    const auto bufferMb = (double)audio->frames * (double)audio->channels.size() * sizeof(float) / (1 << 20);
    std::cout << "  " << files[0].getFileName() << " stem 1: " << juce::String(seconds, 1) << " s, "
              << audio->channels.size() << " ch, decoded in " << juce::String(ms, 0) << " ms, buffers "
              << juce::String(bufferMb, 1) << " MiB, RSS +" << (residentKb() - before) / 1024 << " MiB\n";
    // A stereo float track takes about 20 MiB a minute.
    EXPECT_LT(bufferMb, 21.0 * seconds / 60.0);
}

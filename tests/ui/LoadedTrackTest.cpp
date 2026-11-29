// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "ui/LoadedTrack.h"
#include "TinyA3mkv.h"

#include <gtest/gtest.h>

#include <limits>

#include <algorithm>

namespace
{
a3t::OpenResult openResult(a3t::Status status, int audioTracks, int rate, double seconds)
{
    a3t::OpenResult r;
    r.status = status;
    r.layout.audioTracks = audioTracks;
    r.layout.sampleRate = rate;
    r.layout.lengthFrames = (juce::int64)(seconds * rate);
    return r;
}
} // namespace

TEST(LoadedTrack, LoadsAFiveTrackFile)
{
    tiny::TempDir temp;
    tiny::Spec spec;
    spec.events = {tiny::shot(0, 4.0), tiny::shot(2, 1.0), tiny::shot(3, 2.0)};
    const auto file = tiny::write(temp.dir, "five", spec);

    const auto loaded = loadTrack(file);
    ASSERT_NE(loaded.track, nullptr) << loaded.error;
    EXPECT_TRUE(loaded.error.isEmpty());
    EXPECT_EQ(loaded.track->audioTracks(), 5);
    EXPECT_EQ(loaded.track->stemCount(), 4);
    EXPECT_EQ(loaded.track->events.size(), 3u);
    ASSERT_TRUE(loaded.track->waveform.has_value());
    EXPECT_EQ(loaded.track->waveform->tracks, 5);
    EXPECT_EQ(loaded.track->open.status, a3t::Status::ok);
    EXPECT_EQ(loaded.track->file, file);
}

TEST(LoadedTrack, AFileWithoutWaveformLoadsWithoutOne)
{
    tiny::TempDir temp;
    tiny::Spec spec;
    spec.waveform = false;
    const auto loaded = loadTrack(tiny::write(temp.dir, "bare", spec));
    ASSERT_NE(loaded.track, nullptr) << loaded.error;
    EXPECT_FALSE(loaded.track->waveform.has_value());
}

TEST(LoadedTrack, AFileWithTwoStemsReportsTwo)
{
    tiny::TempDir temp;
    tiny::Spec spec;
    spec.stems = 2;
    const auto loaded = loadTrack(tiny::write(temp.dir, "two", spec));
    ASSERT_NE(loaded.track, nullptr) << loaded.error;
    EXPECT_EQ(loaded.track->audioTracks(), 3);
    EXPECT_EQ(loaded.track->stemCount(), 2);
}

TEST(LoadedTrack, EventsComeSorted)
{
    tiny::TempDir temp;
    tiny::Spec spec;
    spec.events = {tiny::shot(1, 8.0), tiny::shot(0, 2.0), tiny::shot(3, 2.0), tiny::shot(2, 0.0)};
    const auto loaded = loadTrack(tiny::write(temp.dir, "sorted", spec));
    ASSERT_NE(loaded.track, nullptr) << loaded.error;
    auto expected = loaded.track->events;
    a3t::sortEvents(expected);
    ASSERT_EQ(loaded.track->events.size(), 4u);
    for (size_t i = 0; i < expected.size(); ++i)
    {
        EXPECT_EQ(loaded.track->events[i].beat, expected[i].beat);
        EXPECT_EQ(loaded.track->events[i].stem, expected[i].stem);
    }
    EXPECT_TRUE(std::is_sorted(loaded.track->events.begin(), loaded.track->events.end(),
                               [](const a3t::Event& a, const a3t::Event& b) { return a.beat < b.beat; }));
}

TEST(LoadedTrack, ARefusedFileNamesTheReason)
{
    EXPECT_TRUE(refusalFor(openResult(a3t::Status::ok, 5, 44100, 200.0)).isEmpty());
    EXPECT_TRUE(refusalFor(openResult(a3t::Status::damaged, 5, 44100, 200.0)).isEmpty());

    EXPECT_TRUE(refusalFor(openResult(a3t::Status::none, 0, 0, 0.0)).containsIgnoreCase("not a readable"));
    EXPECT_TRUE(refusalFor(openResult(a3t::Status::newer, 5, 44100, 200.0)).containsIgnoreCase("newer"));
    EXPECT_TRUE(refusalFor(openResult(a3t::Status::ok, 0, 44100, 200.0)).containsIgnoreCase("no audio"));
    EXPECT_TRUE(refusalFor(openResult(a3t::Status::ok, 5, 48000, 200.0)).contains("44100"));
    const auto sixHours = refusalFor(openResult(a3t::Status::ok, 5, 44100, 6 * 3600.0));
    EXPECT_TRUE(sixHours.contains("too long for the preview in this version")) << sixHours;
}

TEST(LoadedTrack, TheMemoryBudgetDecidesTheLength)
{
    // Four stereo float stems: the longest a five-track file may be.
    const auto limitSeconds = (double)previewBudgetBytes / (44100.0 * 2 * sizeof(float) * 4);
    EXPECT_TRUE(refusalFor(openResult(a3t::Status::ok, 5, 44100, limitSeconds - 1.0)).isEmpty());
    EXPECT_FALSE(refusalFor(openResult(a3t::Status::ok, 5, 44100, limitSeconds + 1.0)).isEmpty());
    EXPECT_TRUE(refusalFor(openResult(a3t::Status::ok, 3, 44100, 25 * 60.0)).isEmpty())
        << "two stems fit longer than the old 20 minutes";
    EXPECT_EQ(previewBudgetBytes, (juce::int64)3 << 29) << "1.5 GiB";
}

TEST(LoadedTrack, PreviewBytesCountFloatSamplesAndSaturate)
{
    EXPECT_EQ(previewBytes(44100, 2, 4), (juce::int64)44100 * 2 * 4 * 4);
    EXPECT_EQ(previewBytes(0, 2, 4), 0);
    EXPECT_EQ(previewBytes(std::numeric_limits<juce::int64>::max() / 2, 2, 4), std::numeric_limits<juce::int64>::max());
    EXPECT_EQ(previewBytes(-1, 2, 4), std::numeric_limits<juce::int64>::max()) << "a negative length never fits";
}

TEST(LoadedTrack, ANonFileIsRefusedWithAReason)
{
    tiny::TempDir temp;
    const auto junk = temp.dir.getChildFile("junk.a3mkv");
    junk.replaceWithText("not matroska");
    const auto loaded = loadTrack(junk);
    EXPECT_EQ(loaded.track, nullptr);
    EXPECT_FALSE(loaded.error.isEmpty());

    const auto empty = temp.dir.getChildFile("empty.a3mkv");
    empty.create();
    EXPECT_EQ(loadTrack(empty).track, nullptr);
    EXPECT_EQ(loadTrack(temp.dir.getChildFile("absent.a3mkv")).track, nullptr);
}

// A one-off look at the real library: five files load through the capped readers.
TEST(LoadedTrack, FiveFilesOfTheRealLibraryLoad)
{
    const auto library = tiny::realLibrary();
    if (!library.isDirectory())
        GTEST_SKIP() << library.getFullPathName() << " is absent";
    auto files = library.findChildFiles(juce::File::findFiles, true, "*.a3mkv");
    files.sort();
    if (files.size() < 5)
        GTEST_SKIP() << "fewer than five .a3mkv files";
    for (int i = 0; i < 5; ++i)
    {
        const auto started = juce::Time::getMillisecondCounterHiRes();
        const auto loaded = loadTrack(files[i]);
        const auto ms = juce::Time::getMillisecondCounterHiRes() - started;
        ASSERT_NE(loaded.track, nullptr) << files[i].getFullPathName() << ": " << loaded.error;
        std::cout << "  " << files[i].getFileName() << ": tracks " << loaded.track->audioTracks() << ", events "
                  << loaded.track->events.size() << ", waveform " << (loaded.track->waveform ? "yes" : "no") << ", "
                  << juce::String(ms, 1) << " ms\n";
    }
}

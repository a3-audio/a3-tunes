// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "ui/DroppedFile.h"
#include "ui/LoadedTrack.h"
#include "ui/TrackAudio.h"
#include "TestAudio.h"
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

namespace
{
juce::File plainFixture(const juce::File& dir, const juce::String& name, bool flac, bool aiff = false,
                        double rate = 44100.0)
{
    testaudio::Format format;
    format.flac = flac;
    format.aiff = aiff;
    format.bits = 16;
    format.sampleRate = rate;
    const auto file = dir.getChildFile(name);
    EXPECT_TRUE(testaudio::writeSine(file, 0.25, 0.3f, format)) << name;
    return file;
}
} // namespace

TEST(LoadedTrack, APlainWavLoadsAsAnOriginalOnlyTrack)
{
    tiny::TempDir temp;
    const auto file = plainFixture(temp.dir, "plain.wav", false);
    const auto loaded = loadPlainAudio(file);
    ASSERT_NE(loaded.track, nullptr) << loaded.error;
    const auto& track = *loaded.track;
    EXPECT_EQ(track.source, TrackSource::originalOnly);
    EXPECT_TRUE(track.originalOnly());
    EXPECT_FALSE(track.hasStems());
    EXPECT_EQ(track.audioTracks(), 1);
    EXPECT_EQ(track.stemCount(), 0);
    EXPECT_EQ(track.open.layout.sampleRate, 44100);
    EXPECT_EQ(track.open.layout.lengthFrames, 11025);
    EXPECT_TRUE(track.events.empty());
    EXPECT_FALSE(track.waveform.has_value()) << "the session computes it in memory";
    EXPECT_EQ(track.sidecar.state, RigSidecar::State::none);
    EXPECT_TRUE(track.separable) << track.notSeparable;
    EXPECT_EQ(track.stamp, stampOf(file));
}

TEST(LoadedTrack, LoadTrackTakesPlainAudioAndRefusesWhatTheClassifierRefuses)
{
    tiny::TempDir temp;
    for (const auto& file : {plainFixture(temp.dir, "a.wav", false), plainFixture(temp.dir, "b.flac", true),
                             plainFixture(temp.dir, "c.aiff", false, true)})
    {
        const auto loaded = loadTrack(file);
        ASSERT_NE(loaded.track, nullptr) << file.getFileName() << ": " << loaded.error;
        EXPECT_TRUE(loaded.track->originalOnly()) << file.getFileName();
    }
    const auto high = loadTrack(plainFixture(temp.dir, "high.wav", false, false, 48000.0));
    EXPECT_EQ(high.track, nullptr);
    EXPECT_TRUE(high.error.contains("48000 Hz")) << high.error;

    const auto mp3 = temp.dir.getChildFile("song.mp3");
    mp3.replaceWithText("ID3 not really");
    const auto refused = loadTrack(mp3);
    EXPECT_EQ(refused.track, nullptr);
    EXPECT_TRUE(refused.error.contains(".mp3")) << refused.error;

    const auto a3mkv = loadTrack(tiny::write(temp.dir, "five", {}));
    ASSERT_NE(a3mkv.track, nullptr);
    EXPECT_EQ(a3mkv.track->source, TrackSource::a3mkv);
    EXPECT_TRUE(a3mkv.track->hasStems());
    EXPECT_EQ(loadPlainAudio(a3mkv.track->file).track, nullptr) << "an .a3mkv is not plain audio";
}

TEST(LoadedTrack, PlaybackIsAsLongAsTheClassifierSays)
{
    // Two decoders read a plain file: JUCE's header (the classifier, prepare's gate) and a3t's
    // (the layout, the decode). What plays is the layout's length, and the header agrees with it
    // within plainLengthToleranceFrames.
    tiny::TempDir temp;
    for (const auto& file : {plainFixture(temp.dir, "a.wav", false), plainFixture(temp.dir, "b.flac", true),
                             plainFixture(temp.dir, "c.aiff", false, true)})
    {
        const auto dropped = classifyDropped(file);
        const auto loaded = loadPlainAudio(file);
        ASSERT_NE(loaded.track, nullptr) << loaded.error;
        std::atomic<bool> cancel{false};
        juce::String error;
        const auto audio = decodeTrackAudio(file, 0, cancel, error);
        ASSERT_NE(audio, nullptr) << error;
        EXPECT_EQ(audio->frames, loaded.track->open.layout.lengthFrames) << file.getFileName();
        EXPECT_EQ(audio->frames, dropped.lengthFrames) << file.getFileName();
        EXPECT_LE(std::abs(dropped.headerFrames - audio->frames), plainLengthToleranceFrames) << file.getFileName();
    }
}

TEST(LoadedTrack, AHeaderThatLiesPlaysTheDecodersLength)
{
    tiny::TempDir temp;
    const auto file = plainFixture(temp.dir, "cut.flac", true);
    juce::MemoryBlock bytes;
    file.loadFileAsData(bytes);
    auto* b = static_cast<juce::uint8*>(bytes.getData());
    b[25] = (juce::uint8)(b[25] + 100); // STREAMINFO's total samples, lowest byte: 100 frames more
    file.replaceWithData(bytes.getData(), bytes.getSize());

    const auto loaded = loadPlainAudio(file);
    ASSERT_NE(loaded.track, nullptr) << loaded.error;
    std::atomic<bool> cancel{false};
    juce::String error;
    const auto audio = decodeTrackAudio(file, 0, cancel, error);
    ASSERT_NE(audio, nullptr) << error;
    EXPECT_EQ(loaded.track->open.layout.lengthFrames, audio->frames);
    EXPECT_FALSE(loaded.track->separable);
}

// A converted file has its fields empty and the original's tags in track.tags: loading fills the empty fields.
TEST(LoadedTrack, EmptyFieldsAreFilledFromTheOriginalsTags)
{
    tiny::TempDir temp;
    tiny::Spec spec;
    spec.title = "Bec - Humanoid";
    spec.tags = {{"title", "Humanoid", {}}, {"artist", "Bec", {}}, {"date", "2023-03-10", {}}};
    const auto file = tiny::write(temp.dir, "converted", spec);

    const auto loaded = loadTrack(file);
    ASSERT_NE(loaded.track, nullptr) << loaded.error;
    const auto& track = loaded.track->open.data.track;
    EXPECT_EQ(track.artist, "Bec");
    EXPECT_EQ(track.year, 2023);
    EXPECT_EQ(track.title, "Bec - Humanoid");
    EXPECT_EQ(track.tags.size(), 3u) << "the original's tags stay as they were";
}

TEST(LoadedTrack, AFieldTheFileHasIsKept)
{
    tiny::TempDir temp;
    tiny::Spec spec;
    spec.artist = "Mine";
    spec.tags = {{"artist", "Bec", {}}};
    const auto loaded = loadTrack(tiny::write(temp.dir, "own", spec));
    ASSERT_NE(loaded.track, nullptr) << loaded.error;
    EXPECT_EQ(loaded.track->open.data.track.artist, "Mine");
}

// A save writes the head of the file in place: the length stays and the time may not move, so the stamp has to see
// the bytes too (another writer in the same clock tick would otherwise go unnoticed).
TEST(LoadedTrack, TheStampSeesABytewiseChangeThatKeepsSizeAndTime)
{
    tiny::TempDir temp;
    const auto file = temp.dir.getChildFile("stamp.bin");
    juce::MemoryBlock bytes(4096);
    bytes.fillWith(7);
    ASSERT_TRUE(file.replaceWithData(bytes.getData(), bytes.getSize()));
    const auto when = file.getLastModificationTime();
    const auto before = stampOf(file);

    bytes[100] = 8;
    ASSERT_TRUE(file.replaceWithData(bytes.getData(), bytes.getSize()));
    ASSERT_TRUE(file.setLastModificationTime(when));
    const auto after = stampOf(file);

    EXPECT_EQ(before.size, after.size);
    EXPECT_EQ(before.modifiedMs, after.modifiedMs);
    EXPECT_NE(before, after);
}

TEST(LoadedTrack, TheStampOfTheSameFileIsTheSameAgain)
{
    tiny::TempDir temp;
    const auto file = temp.dir.getChildFile("same.bin");
    juce::MemoryBlock bytes(300000);
    bytes.fillWith(3);
    ASSERT_TRUE(file.replaceWithData(bytes.getData(), bytes.getSize()));
    EXPECT_EQ(stampOf(file), stampOf(file));
}

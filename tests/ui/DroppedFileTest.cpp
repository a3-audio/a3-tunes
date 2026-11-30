// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "ui/DroppedFile.h"
#include "ui/LoadedTrack.h"
#include "TestAudio.h"
#include "TinyA3mkv.h"

#include <Prepare.h>

#include <gtest/gtest.h>

namespace
{
constexpr double fixtureSeconds = 0.25; // 11025 frames: each fixture stays far below 100 kB
constexpr juce::int64 fixtureFrames = 11025;

testaudio::Format wavFormat(double rate = 44100.0, int channels = 2)
{
    testaudio::Format format;
    format.flac = false;
    format.bits = 16;
    format.sampleRate = rate;
    format.channels = channels;
    return format;
}

testaudio::Format aiffFormat()
{
    auto format = wavFormat();
    format.aiff = true;
    return format;
}

testaudio::Format flacFormat()
{
    auto format = wavFormat();
    format.flac = true;
    return format;
}

juce::File fixture(const juce::File& dir, const juce::String& name, const testaudio::Format& format,
                   double seconds = fixtureSeconds)
{
    const auto file = dir.getChildFile(name);
    EXPECT_TRUE(testaudio::writeSine(file, seconds, 0.3f, format)) << name;
    EXPECT_LT(file.getSize(), 100 * 1024) << name;
    return file;
}

// A FLAC whose STREAMINFO claims `extra` frames more than its frames hold: a header that lies.
void lengthenStreamInfo(const juce::File& flac, juce::int64 extra)
{
    juce::MemoryBlock bytes;
    ASSERT_TRUE(flac.loadFileAsData(bytes));
    auto* b = static_cast<juce::uint8*>(bytes.getData());
    ASSERT_EQ(juce::String::fromUTF8((const char*)b, 4), "fLaC");
    // fLaC, the block header (4), then STREAMINFO: 10 bytes of sizes, then 64 bits holding the rate
    // (20), channels (3), bits (5) and the total samples (36).
    juce::uint64 packed = 0;
    for (int i = 18; i < 26; ++i)
        packed = (packed << 8) | b[i];
    constexpr juce::uint64 totalMask = ((juce::uint64)1 << 36) - 1;
    const auto total = (packed & totalMask) + (juce::uint64)extra;
    packed = (packed & ~totalMask) | (total & totalMask);
    for (int i = 25; i >= 18; --i, packed >>= 8)
        b[i] = (juce::uint8)(packed & 0xff);
    ASSERT_TRUE(flac.replaceWithData(bytes.getData(), bytes.getSize()));
}

DroppedFile judged(const AudioFacts& facts)
{
    DroppedFile dropped;
    judgePlainAudio(dropped, facts, "song.flac");
    return dropped;
}

AudioFacts facts(double seconds, int rate = 44100, int channels = 2)
{
    const auto frames = (juce::int64)(seconds * rate);
    return {rate, channels, frames, frames};
}
} // namespace

TEST(DroppedFile, TheFirstBytesNameTheType)
{
    const auto typeOf = [](const char* text, size_t size) { return audioTypeOfHeader(text, size); };
    EXPECT_EQ(typeOf("RIFF\x10\0\0\0WAVEfmt ", 16), AudioType::wav);
    EXPECT_EQ(typeOf("RF64\xff\xff\xff\xffWAVEds64", 16), AudioType::wav);
    EXPECT_EQ(typeOf("FORM\0\0\0\x10" "AIFFCOMM", 16), AudioType::aiff);
    EXPECT_EQ(typeOf("FORM\0\0\0\x10" "AIFCFVER", 16), AudioType::aiff);
    EXPECT_EQ(typeOf("fLaC\0\0\0\x22", 8), AudioType::flac);
    EXPECT_EQ(typeOf("\x1a\x45\xdf\xa3\x01\0\0\0", 8), AudioType::a3mkv);
    EXPECT_EQ(typeOf("ID3\x04\0\0\0\0\0\0\0\0", 12), AudioType::unknown) << "MP3 is not opened";
    EXPECT_EQ(typeOf("OggS\0\x02\0\0\0\0\0\0", 12), AudioType::unknown);
    EXPECT_EQ(typeOf("RIFF\x10\0\0\0AVI LIST", 16), AudioType::unknown) << "RIFF alone is not WAV";
    EXPECT_EQ(typeOf("RIFF", 4), AudioType::unknown) << "too short to tell";
    EXPECT_EQ(typeOf("", 0), AudioType::unknown);
}

TEST(DroppedFile, WavAiffAndFlacOpenAsPlainAudio)
{
    tiny::TempDir temp;
    const std::pair<juce::File, AudioType> cases[] = {
        {fixture(temp.dir, "a.wav", wavFormat()), AudioType::wav},
        {fixture(temp.dir, "b.aiff", aiffFormat()), AudioType::aiff},
        {fixture(temp.dir, "c.flac", flacFormat()), AudioType::flac},
        {fixture(temp.dir, "d.WAV", wavFormat(44100.0, 1)), AudioType::wav},
    };
    for (const auto& [file, type] : cases)
    {
        const auto dropped = classifyDropped(file);
        EXPECT_EQ(dropped.kind, DroppedKind::plainAudio) << file.getFileName() << ": " << dropped.refusal;
        EXPECT_EQ(dropped.type, type) << file.getFileName();
        EXPECT_EQ(dropped.sampleRate, 44100) << file.getFileName();
        EXPECT_EQ(dropped.lengthFrames, fixtureFrames) << file.getFileName();
        EXPECT_EQ(dropped.headerFrames, fixtureFrames) << file.getFileName();
        EXPECT_TRUE(dropped.separable) << file.getFileName() << ": " << dropped.notSeparable;
        EXPECT_TRUE(dropped.refusal.isEmpty()) << dropped.refusal;
    }
    EXPECT_EQ(classifyDropped(cases[0].first).channels, 2);
    EXPECT_EQ(classifyDropped(cases[3].first).channels, 1);
}

TEST(DroppedFile, AnA3mkvIsLeftToTheEditorsLoader)
{
    tiny::TempDir temp;
    const auto file = tiny::write(temp.dir, "track", {});
    const auto dropped = classifyDropped(file);
    EXPECT_EQ(dropped.kind, DroppedKind::a3mkv);
    EXPECT_EQ(dropped.type, AudioType::a3mkv);
}

TEST(DroppedFile, OtherTypesAreRefusedByName)
{
    tiny::TempDir temp;
    const auto mp3 = temp.dir.getChildFile("song.mp3");
    mp3.replaceWithText("ID3 not really");
    const auto dropped = classifyDropped(mp3);
    EXPECT_EQ(dropped.kind, DroppedKind::refused);
    EXPECT_TRUE(dropped.refusal.contains("song.mp3")) << dropped.refusal;
    EXPECT_TRUE(dropped.refusal.contains(".mp3")) << dropped.refusal;
    EXPECT_TRUE(dropped.refusal.contains("WAV, AIFF, FLAC")) << dropped.refusal;

    // A WAV under another name is still not one of the three: prepare would not take it.
    const auto renamed = fixture(temp.dir, "song.ogg", wavFormat());
    EXPECT_EQ(classifyDropped(renamed).kind, DroppedKind::refused);
    const auto bare = fixture(temp.dir, "noextension", wavFormat());
    EXPECT_EQ(classifyDropped(bare).kind, DroppedKind::refused);
}

TEST(DroppedFile, AHeaderThatIsNotItsNameIsRefused)
{
    tiny::TempDir temp;
    const auto flacInside = temp.dir.getChildFile("song.wav");
    fixture(temp.dir, "real.flac", flacFormat()).copyFileTo(flacInside);
    const auto dropped = classifyDropped(flacInside);
    EXPECT_EQ(dropped.kind, DroppedKind::refused);
    EXPECT_TRUE(dropped.refusal.contains("FLAC")) << dropped.refusal;

    const auto junk = temp.dir.getChildFile("junk.flac");
    junk.replaceWithText("this is not audio at all");
    const auto unread = classifyDropped(junk);
    EXPECT_EQ(unread.kind, DroppedKind::refused);
    EXPECT_TRUE(unread.refusal.contains("cannot read junk.flac")) << unread.refusal;
}

TEST(DroppedFile, FoldersAndAbsentFilesAreRefused)
{
    tiny::TempDir temp;
    const auto folder = temp.dir.getChildFile("album.flac");
    folder.createDirectory();
    const auto dropped = classifyDropped(folder);
    EXPECT_EQ(dropped.kind, DroppedKind::refused);
    EXPECT_TRUE(dropped.refusal.contains("folder")) << dropped.refusal;
    EXPECT_EQ(classifyDropped(temp.dir.getChildFile("absent.wav")).kind, DroppedKind::refused);
}

TEST(DroppedFile, FortyEightKilohertzIsRefused)
{
    tiny::TempDir temp;
    const auto dropped = classifyDropped(fixture(temp.dir, "high.wav", wavFormat(48000.0)));
    EXPECT_EQ(dropped.kind, DroppedKind::refused);
    EXPECT_TRUE(dropped.refusal.contains("48000 Hz")) << dropped.refusal;
    EXPECT_TRUE(dropped.refusal.contains("44.1 kHz")) << dropped.refusal;
}

TEST(DroppedFile, MoreThanTwoChannelsAreRefused)
{
    tiny::TempDir temp;
    const auto dropped = classifyDropped(fixture(temp.dir, "surround.wav", wavFormat(44100.0, 3)));
    EXPECT_EQ(dropped.kind, DroppedKind::refused);
    EXPECT_TRUE(dropped.refusal.contains("3 channels")) << dropped.refusal;
}

TEST(DroppedFile, AFileWithoutAudioIsRefused)
{
    tiny::TempDir temp;
    const auto dropped = classifyDropped(fixture(temp.dir, "empty.wav", wavFormat(), 0.0));
    EXPECT_EQ(dropped.kind, DroppedKind::refused);
    EXPECT_TRUE(dropped.refusal.contains("no audio")) << dropped.refusal;
}

TEST(DroppedFile, AHeaderThatLiesPlaysWhatIsThereButIsNotSeparated)
{
    tiny::TempDir temp;
    const auto file = fixture(temp.dir, "cut.flac", flacFormat());
    lengthenStreamInfo(file, 4410);
    const auto dropped = classifyDropped(file);
    EXPECT_EQ(dropped.kind, DroppedKind::plainAudio) << dropped.refusal;
    EXPECT_EQ(dropped.headerFrames, fixtureFrames + 4410);
    EXPECT_EQ(dropped.lengthFrames, fixtureFrames) << "what plays is what the decoder finds";
    EXPECT_FALSE(dropped.separable);
    EXPECT_TRUE(dropped.notSeparable.contains("header")) << dropped.notSeparable;
}

TEST(DroppedFile, TheRulesOnLengthRateAndChannels)
{
    EXPECT_TRUE(judged(facts(60.0)).separable);
    EXPECT_EQ(judged(facts(60.0)).kind, DroppedKind::plainAudio);

    const auto atLimit = judged(facts(longestTrackSeconds));
    EXPECT_TRUE(atLimit.separable) << "prepare takes 20 minutes exactly";
    const auto longer = judged(facts(longestTrackSeconds + 1.0));
    EXPECT_EQ(longer.kind, DroppedKind::plainAudio) << "it plays";
    EXPECT_FALSE(longer.separable);
    EXPECT_TRUE(longer.notSeparable.contains("20 min")) << longer.notSeparable;

    // One stereo track of float samples: what the preview holds of an original-only track.
    const auto budgetSeconds = (double)previewBudgetBytes / (44100.0 * 2 * sizeof(float));
    EXPECT_EQ(judged(facts(budgetSeconds - 1.0)).kind, DroppedKind::plainAudio);
    const auto tooLong = judged(facts(budgetSeconds + 1.0));
    EXPECT_EQ(tooLong.kind, DroppedKind::refused);
    EXPECT_TRUE(tooLong.refusal.contains("too long for the preview")) << tooLong.refusal;

    EXPECT_EQ(judged(facts(60.0, 48000)).kind, DroppedKind::refused);
    EXPECT_EQ(judged(facts(60.0, 44100, 3)).kind, DroppedKind::refused);
    EXPECT_EQ(judged(facts(0.0)).kind, DroppedKind::refused);

    auto off = facts(60.0);
    off.headerFrames += plainLengthToleranceFrames;
    EXPECT_TRUE(judged(off).separable) << "within the tolerance";
    off.headerFrames += 1;
    EXPECT_FALSE(judged(off).separable) << "past it";
    EXPECT_EQ(judged(off).kind, DroppedKind::plainAudio);
}

TEST(DroppedFile, SeveralPathsKeepTheirOrder)
{
    tiny::TempDir temp;
    const auto wav = fixture(temp.dir, "a.wav", wavFormat());
    const auto folder = temp.dir.getChildFile("folder");
    folder.createDirectory();
    const auto results = classifyDropped(juce::StringArray{wav.getFullPathName(), folder.getFullPathName()});
    ASSERT_EQ(results.size(), 2u);
    EXPECT_EQ(results[0].file, wav);
    EXPECT_EQ(results[0].kind, DroppedKind::plainAudio);
    EXPECT_EQ(results[1].kind, DroppedKind::refused);
}

TEST(DroppedFile, ClassifyingWritesNothing)
{
    tiny::TempDir temp;
    const auto file = fixture(temp.dir, "a.flac", flacFormat());
    const auto before = file.getLastModificationTime();
    juce::MemoryBlock bytesBefore, bytesAfter;
    file.loadFileAsData(bytesBefore);
    juce::Thread::sleep(20);
    classifyDropped(file);
    file.loadFileAsData(bytesAfter);
    EXPECT_EQ(bytesBefore, bytesAfter);
    EXPECT_EQ(file.getLastModificationTime(), before);
}

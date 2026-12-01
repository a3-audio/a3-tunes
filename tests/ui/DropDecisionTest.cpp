// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "ui/DropDecision.h"
#include "TestAudio.h"
#include "TinyA3mkv.h"

#include <gtest/gtest.h>

namespace
{
DroppedFile plain(const juce::String& path, bool separable = true)
{
    DroppedFile dropped;
    dropped.file = juce::File(path);
    dropped.kind = DroppedKind::plainAudio;
    dropped.type = AudioType::flac;
    dropped.sampleRate = 44100;
    dropped.channels = 2;
    dropped.lengthFrames = dropped.headerFrames = 44100;
    dropped.separable = separable;
    if (!separable)
        dropped.notSeparable = "longer than 20 min: it plays here, but the separator takes 20 min at most";
    return dropped;
}

DroppedFile a3mkv(const juce::String& path)
{
    DroppedFile dropped;
    dropped.file = juce::File(path);
    dropped.kind = DroppedKind::a3mkv;
    dropped.type = AudioType::a3mkv;
    return dropped;
}

DroppedFile refused(const juce::String& path, const juce::String& text)
{
    DroppedFile dropped;
    dropped.file = juce::File(path);
    dropped.refusal = text;
    return dropped;
}

const juce::String txtRefusal = "notes.txt: .txt files are not opened; open WAV, AIFF, FLAC or .a3mkv";
const juce::String highRefusal = "high.wav is 48000 Hz; A3 Tunes plays and separates 44.1 kHz only: convert it first";
} // namespace

TEST(DropDecision, NothingDroppedOpensNothingAndSaysNothing)
{
    const auto decision = decideDrop(std::vector<DroppedFile>{}, {});
    EXPECT_FALSE(decision.open.has_value());
    EXPECT_TRUE(decision.refusals.empty());
    EXPECT_EQ(decision.more, 0);
    EXPECT_TRUE(decision.note().isEmpty());
}

TEST(DropDecision, OnePlainFileOpens)
{
    const auto decision = decideDrop({plain("/music/song.flac")}, {});
    ASSERT_TRUE(decision.open.has_value());
    EXPECT_EQ(decision.open->file, juce::File("/music/song.flac"));
    EXPECT_FALSE(decision.alreadyOpen);
    EXPECT_TRUE(decision.refusals.empty());
    EXPECT_EQ(decision.more, 0);
    EXPECT_TRUE(decision.note().isEmpty()) << decision.note();
}

TEST(DropDecision, AnA3mkvOpensAsTheLibraryOpensIt)
{
    const auto decision = decideDrop({a3mkv("/music/set.a3mkv")}, {});
    ASSERT_TRUE(decision.open.has_value());
    EXPECT_EQ(decision.open->kind, DroppedKind::a3mkv);
}

TEST(DropDecision, AFileThatIsNotSeparableStillOpens)
{
    const auto decision = decideDrop({plain("/music/long.wav", false)}, {});
    ASSERT_TRUE(decision.open.has_value());
    EXPECT_FALSE(decision.open->separable);
}

TEST(DropDecision, ARefusedFileOpensNothingAndTheNoteSaysWhy)
{
    const auto decision = decideDrop({refused("/music/notes.txt", txtRefusal)}, {});
    EXPECT_FALSE(decision.open.has_value());
    ASSERT_EQ(decision.refusals.size(), 1u);
    EXPECT_EQ(decision.refusals[0].file, juce::File("/music/notes.txt"));
    EXPECT_EQ(decision.refusals[0].text, txtRefusal);
    EXPECT_TRUE(decision.note().contains(txtRefusal)) << decision.note();
}

TEST(DropDecision, SeveralFilesOpenTheFirstThatCanAndCountTheRest)
{
    const auto decision = decideDrop({refused("/music/notes.txt", txtRefusal), plain("/music/first.flac"),
                                      refused("/music/high.wav", highRefusal), plain("/music/second.wav"),
                                      a3mkv("/music/third.a3mkv")},
                                     {});
    ASSERT_TRUE(decision.open.has_value());
    EXPECT_EQ(decision.open->file, juce::File("/music/first.flac")) << "the first that can open, not the last";
    EXPECT_EQ(decision.more, 2);
    ASSERT_EQ(decision.refusals.size(), 2u);
    EXPECT_EQ(decision.refusals[0].text, txtRefusal);
    EXPECT_EQ(decision.refusals[1].text, highRefusal);
    const auto note = decision.note();
    EXPECT_TRUE(note.contains("2 more files dropped")) << note;
    EXPECT_TRUE(note.contains(txtRefusal)) << note;
    EXPECT_TRUE(note.contains("1 more refused")) << note;
}

TEST(DropDecision, OneMoreFileIsCountedInTheSingular)
{
    const auto decision = decideDrop({plain("/music/a.flac"), plain("/music/b.flac")}, {});
    EXPECT_EQ(decision.more, 1);
    EXPECT_TRUE(decision.note().contains("1 more file dropped")) << decision.note();
}

TEST(DropDecision, TheShownTrackIsNotOpenedAgain)
{
    const auto decision = decideDrop({plain("/music/song.flac")}, juce::File("/music/song.flac"));
    ASSERT_TRUE(decision.open.has_value());
    EXPECT_TRUE(decision.alreadyOpen);
    EXPECT_TRUE(decision.note().contains("song.flac is already open")) << decision.note();

    EXPECT_FALSE(decideDrop({plain("/music/song.flac")}, juce::File("/music/other.flac")).alreadyOpen);
}

TEST(DropDecision, PathsAreClassifiedByTheirHeaders)
{
    tiny::TempDir temp;
    testaudio::Format format;
    format.bits = 16;
    format.flac = false;
    const auto wav = temp.dir.getChildFile("a.wav");
    ASSERT_TRUE(testaudio::writeSine(wav, 0.25, 0.3f, format));
    auto high = format;
    high.sampleRate = 48000.0;
    const auto highWav = temp.dir.getChildFile("high.wav");
    ASSERT_TRUE(testaudio::writeSine(highWav, 0.25, 0.3f, high));
    const auto text = temp.dir.getChildFile("notes.txt");
    ASSERT_TRUE(text.replaceWithText("not audio"));
    const auto liar = temp.dir.getChildFile("liar.flac");
    ASSERT_TRUE(wav.copyFileTo(liar));

    const auto decision = decideDrop(juce::StringArray{text.getFullPathName(), highWav.getFullPathName(),
                                                       liar.getFullPathName(), wav.getFullPathName()},
                                     {});
    ASSERT_TRUE(decision.open.has_value());
    EXPECT_EQ(decision.open->file, wav);
    EXPECT_EQ(decision.open->kind, DroppedKind::plainAudio);
    ASSERT_EQ(decision.refusals.size(), 3u);
    EXPECT_TRUE(decision.refusals[0].text.contains(".txt files are not opened")) << decision.refusals[0].text;
    EXPECT_TRUE(decision.refusals[1].text.contains("48000 Hz")) << decision.refusals[1].text;
    EXPECT_TRUE(decision.refusals[2].text.contains("not what its name says")) << decision.refusals[2].text;
    EXPECT_EQ(decision.more, 0);
}

TEST(DropDecision, TheSeparableOriginalsAreListedInDropOrder)
{
    auto tooLong = plain("/music/long.flac");
    tooLong.separable = false;
    tooLong.notSeparable = "longer than 20 min";
    const auto decision = decideDrop({a3mkv("/music/done.a3mkv"), plain("/music/a.flac"), tooLong,
                                      refused("/music/notes.txt", txtRefusal), plain("/music/b.wav")},
                                     {});
    ASSERT_EQ(decision.separable.size(), 2u);
    EXPECT_EQ(decision.separable[0], juce::File("/music/a.flac"));
    EXPECT_EQ(decision.separable[1], juce::File("/music/b.wav"));
}

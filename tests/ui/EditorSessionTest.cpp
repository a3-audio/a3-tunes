// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "ui/EditorSession.h"
#include "MessagePump.h"
#include "TestAudio.h"
#include "TinyA3mkv.h"

#include <gtest/gtest.h>

namespace
{
struct Outcome
{
    bool done = false;
    juce::String error;
};

EditorSession::Done recordInto(Outcome& outcome)
{
    return [&outcome](const juce::String& error) {
        outcome.done = true;
        outcome.error = error;
    };
}

void render(PlaybackEngine& engine, int blocks = 4)
{
    juce::AudioBuffer<float> buffer(2, 512);
    for (int i = 0; i < blocks; ++i)
        engine.getNextAudioBlock(juce::AudioSourceChannelInfo(buffer));
}
} // namespace

TEST(EditorSession, OpensAFixtureAndReportsStems)
{
    tiny::TempDir temp;
    const auto file = tiny::write(temp.dir, "session");
    EditorSession session;
    juce::StringArray progress;
    session.onProgress = [&progress](const juce::String& text) { progress.add(text); };
    Outcome outcome;
    session.open(file, recordInto(outcome));
    EXPECT_TRUE(session.loading());

    ASSERT_TRUE(uitest::pumpUntil([&] { return outcome.done; }));
    EXPECT_TRUE(outcome.error.isEmpty()) << outcome.error;
    ASSERT_NE(session.track(), nullptr);
    EXPECT_EQ(session.track()->stemCount(), 4);
    EXPECT_EQ(session.engine().sourceCount(), 4);
    EXPECT_FALSE(session.loading());
    EXPECT_FALSE(progress.isEmpty());
}

TEST(EditorSession, AFileWithoutAWaveformGetsOneInMemoryAndStaysUnwritten)
{
    tiny::TempDir temp;
    tiny::Spec spec;
    spec.waveform = false;
    const auto file = tiny::write(temp.dir, "bare", spec);
    const auto sizeBefore = file.getSize();
    const auto timeBefore = file.getLastModificationTime();
    EditorSession session;
    Outcome outcome;
    session.open(file, recordInto(outcome));
    ASSERT_TRUE(uitest::pumpUntil([&] { return outcome.done; }));
    ASSERT_TRUE(outcome.error.isEmpty()) << outcome.error;
    ASSERT_TRUE(session.track()->waveform.has_value());
    EXPECT_EQ(session.track()->waveform->tracks, 5);
    EXPECT_FALSE(a3t::readWaveform(file).has_value()) << "the file is not written";
    EXPECT_EQ(file.getSize(), sizeBefore);
    EXPECT_EQ(file.getLastModificationTime(), timeBefore);
}

TEST(EditorSession, ARefusedFileReportsTheReason)
{
    tiny::TempDir temp;
    const auto junk = temp.dir.getChildFile("junk.a3mkv");
    junk.replaceWithText("not matroska");
    EditorSession session;
    Outcome outcome;
    session.open(junk, recordInto(outcome));
    ASSERT_TRUE(uitest::pumpUntil([&] { return outcome.done; }));
    EXPECT_FALSE(outcome.error.isEmpty());
    EXPECT_EQ(session.track(), nullptr);
}

TEST(EditorSession, OpeningASecondFileCancelsTheFirst)
{
    tiny::TempDir temp;
    tiny::Spec longer;
    longer.seconds = 6.0;
    longer.waveform = false;
    const auto first = tiny::write(temp.dir, "first", longer);
    tiny::Spec two;
    two.stems = 2;
    two.title = "Second";
    const auto second = tiny::write(temp.dir, "second", two);

    EditorSession session;
    Outcome one, other;
    session.open(first, recordInto(one));
    session.open(second, recordInto(other));
    ASSERT_TRUE(uitest::pumpUntil([&] { return other.done; }));
    uitest::pumpFor(50);
    EXPECT_FALSE(one.done) << "a cancelled load never reports";
    EXPECT_TRUE(other.error.isEmpty()) << other.error;
    EXPECT_EQ(session.track()->file, second);
    EXPECT_EQ(session.engine().sourceCount(), 2);
}

TEST(EditorSession, ModeSwitchChangesTheSourcesAndKeepsThePosition)
{
    tiny::TempDir temp;
    const auto file = tiny::write(temp.dir, "modes");
    EditorSession session;
    Outcome outcome;
    session.open(file, recordInto(outcome));
    ASSERT_TRUE(uitest::pumpUntil([&] { return outcome.done; }));
    ASSERT_EQ(session.engine().sourceCount(), 4);

    session.engine().seekFrames(22050);
    session.engine().play();
    render(session.engine());
    const auto position = session.engine().positionFrames();
    EXPECT_GT(position, 22050);

    Outcome switched;
    session.setMode(StripMode::original, recordInto(switched));
    EXPECT_EQ(session.mode(), StripMode::original);
    ASSERT_TRUE(uitest::pumpUntil([&] { return switched.done; }));
    EXPECT_TRUE(switched.error.isEmpty()) << switched.error;
    EXPECT_EQ(session.engine().sourceCount(), 1);
    EXPECT_EQ(session.playingMode(), StripMode::original);
    EXPECT_EQ(session.engine().positionFrames(), position);
    EXPECT_TRUE(session.engine().playing());

    Outcome back;
    session.setMode(StripMode::stems, recordInto(back));
    ASSERT_TRUE(uitest::pumpUntil([&] { return back.done; }));
    EXPECT_EQ(session.engine().sourceCount(), 4);
    EXPECT_EQ(session.engine().positionFrames(), position);
}

TEST(EditorSession, SwitchingBackBeforeTheDecodeEndsKeepsWhatPlays)
{
    tiny::TempDir temp;
    const auto file = tiny::write(temp.dir, "flip");
    EditorSession session;
    Outcome outcome;
    session.open(file, recordInto(outcome));
    ASSERT_TRUE(uitest::pumpUntil([&] { return outcome.done; }));

    Outcome away, back;
    session.setMode(StripMode::original, recordInto(away));
    session.setMode(StripMode::stems, recordInto(back));
    ASSERT_TRUE(uitest::pumpUntil([&] { return back.done; }));
    uitest::pumpFor(50);
    EXPECT_EQ(session.engine().sourceCount(), 4);
    EXPECT_EQ(session.playingMode(), StripMode::stems);
}

TEST(EditorSession, AModeChosenWhileLoadingIsApplied)
{
    tiny::TempDir temp;
    const auto file = tiny::write(temp.dir, "early");
    EditorSession session;
    Outcome outcome;
    session.open(file, recordInto(outcome));
    session.setMode(StripMode::original);
    ASSERT_TRUE(uitest::pumpUntil([&] { return outcome.done && session.playingMode() == StripMode::original; }));
    EXPECT_EQ(session.engine().sourceCount(), 1);
}

TEST(EditorSession, DestroyingWhileLoadingIsSafe)
{
    tiny::TempDir temp;
    tiny::Spec spec;
    spec.seconds = 6.0;
    spec.waveform = false;
    const auto file = tiny::write(temp.dir, "destroyed", spec);
    Outcome outcome;
    for (int delayMs : {0, 5, 30})
    {
        auto session = std::make_unique<EditorSession>();
        session->open(file, recordInto(outcome));
        juce::Thread::sleep(delayMs);
        session.reset();
        uitest::pumpFor(30); // a result posted before the end must find nobody
    }
    EXPECT_FALSE(outcome.done);
}

namespace
{
juce::File plainWav(const juce::File& dir)
{
    testaudio::Format format;
    format.flac = false;
    format.bits = 16;
    const auto file = dir.getChildFile("plain.wav");
    EXPECT_TRUE(testaudio::writeSine(file, 0.25, 0.3f, format));
    return file;
}
} // namespace

// A one-track file asked for in stems mode would decode no rows at all: a load that "works" with
// nothing to play and an empty strip. The session plays its original instead.
TEST(EditorSession, APlainFileNeverOpensAnEmptyStemsView)
{
    tiny::TempDir temp;
    const auto file = plainWav(temp.dir);
    EditorSession session;
    ASSERT_EQ(session.mode(), StripMode::stems);
    Outcome outcome;
    session.open(file, recordInto(outcome));
    ASSERT_TRUE(uitest::pumpUntil([&] { return outcome.done; }));
    ASSERT_TRUE(outcome.error.isEmpty()) << outcome.error;
    ASSERT_NE(session.track(), nullptr);
    EXPECT_TRUE(session.track()->originalOnly());
    EXPECT_EQ(session.mode(), StripMode::original);
    EXPECT_EQ(session.playingMode(), StripMode::original);
    EXPECT_EQ(session.engine().sourceCount(), 1);
    EXPECT_EQ(session.engine().lengthFrames(), 11025);
    ASSERT_TRUE(session.track()->waveform.has_value()) << "computed in memory";
    EXPECT_EQ(session.track()->waveform->tracks, 1);

    Outcome refused;
    session.setMode(StripMode::stems, recordInto(refused));
    ASSERT_TRUE(uitest::pumpUntil([&] { return refused.done; }));
    EXPECT_TRUE(refused.error.contains("original only")) << refused.error;
    EXPECT_EQ(session.mode(), StripMode::original);
    EXPECT_EQ(session.engine().sourceCount(), 1);
}

TEST(EditorSession, AfterAPlainFileAnA3mkvOpensInTheChosenMode)
{
    tiny::TempDir temp;
    EditorSession session;
    Outcome plain;
    session.open(plainWav(temp.dir), recordInto(plain));
    ASSERT_TRUE(uitest::pumpUntil([&] { return plain.done; }));
    Outcome stems;
    session.open(tiny::write(temp.dir, "stems"), recordInto(stems));
    ASSERT_TRUE(uitest::pumpUntil([&] { return stems.done; }));
    ASSERT_TRUE(stems.error.isEmpty()) << stems.error;
    EXPECT_EQ(session.mode(), StripMode::stems) << "the user's choice was kept";
    EXPECT_EQ(session.engine().sourceCount(), 4);
}

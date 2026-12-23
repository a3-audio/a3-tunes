// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "LevelsInFile.h"
#include "ui/DeckSets.h"
#include "ui/EditorSession.h"
#include "DeckPlay.h"
#include "MessagePump.h"
#include "TestAudio.h"
#include "TinyA3mkv.h"

#include <StemLevelsFile.h>

#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <vector>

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

void render(EditorSession& session, int blocks = 4)
{
    deckplay::render(session, blocks);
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
    EXPECT_EQ(session.transport().sourceCount(), 4);
    EXPECT_FALSE(session.loading());
    EXPECT_FALSE(progress.isEmpty());
}

// Decided 2026-12-16 (it was the other way round): what the file lacks, the load writes into it, so the next load
// reads the waveform instead of decoding five tracks again (9 s for a ten minute track).
TEST(EditorSession, AFileWithoutAWaveformGetsOneAndItIsStoredInTheFile)
{
    tiny::TempDir temp;
    tiny::Spec spec;
    spec.waveform = false;
    const auto file = tiny::write(temp.dir, "bare", spec);
    ASSERT_FALSE(a3t::readWaveform(file).has_value());
    EditorSession session;
    Outcome outcome;
    session.open(file, recordInto(outcome));
    ASSERT_TRUE(uitest::pumpUntil([&] { return outcome.done; }));
    ASSERT_TRUE(outcome.error.isEmpty()) << outcome.error;
    ASSERT_TRUE(session.track()->waveform.has_value());
    EXPECT_EQ(session.track()->waveform->tracks, 5);
    const auto stored = a3t::readWaveform(file);
    ASSERT_TRUE(stored.has_value()) << "the waveform is in the file now";
    EXPECT_EQ(*stored, *session.track()->waveform);
    EXPECT_EQ(session.track()->stamp, stampOf(file)) << "the shown track knows the file as it is now, or a save would be refused";
    EXPECT_TRUE(a3t::verifyTrack(file).ok);
}

TEST(EditorSession, TheStoredWaveformLeavesTheAudioAndTheEventsAlone)
{
    tiny::TempDir temp;
    tiny::Spec spec;
    spec.waveform = false;
    spec.events = {tiny::shot(1, 4.0)};
    const auto file = tiny::write(temp.dir, "bare", spec);
    const auto before = a3t::openTrack(file).data;
    EditorSession session;
    Outcome outcome;
    session.open(file, recordInto(outcome));
    ASSERT_TRUE(uitest::pumpUntil([&] { return outcome.done; }));
    ASSERT_TRUE(outcome.error.isEmpty()) << outcome.error;
    const auto after = a3t::openTrack(file).data;
    EXPECT_EQ(after.events, before.events);
    EXPECT_EQ(after.uuid, before.uuid);
    EXPECT_EQ(after.revision, before.revision) << "storing an analysis is not an edit of the track";
}

TEST(EditorSession, AFileThatHasItIsNotWrittenAgain)
{
    tiny::TempDir temp;
    tiny::Spec spec;
    spec.waveform = false;
    const auto file = tiny::write(temp.dir, "bare", spec);
    for (int load = 0; load < 2; ++load)
    {
        EditorSession session;
        Outcome outcome;
        session.open(file, recordInto(outcome));
        ASSERT_TRUE(uitest::pumpUntil([&] { return outcome.done; }));
        ASSERT_TRUE(outcome.error.isEmpty()) << outcome.error;
        if (load == 0)
            continue;
        juce::MemoryBlock stored;
        ASSERT_TRUE(file.loadFileAsData(stored));
        const auto time = file.getLastModificationTime();
        EditorSession again;
        Outcome second;
        again.open(file, recordInto(second));
        ASSERT_TRUE(uitest::pumpUntil([&] { return second.done; }));
        juce::MemoryBlock after;
        ASSERT_TRUE(file.loadFileAsData(after));
        EXPECT_EQ(after, stored);
        EXPECT_EQ(file.getLastModificationTime(), time);
    }
}

TEST(EditorSession, AFileThatCannotBeWrittenStillLoadsWithTheWaveformInMemory)
{
    tiny::TempDir temp;
    tiny::Spec spec;
    spec.waveform = false;
    const auto file = tiny::write(temp.dir, "bare", spec);
    juce::MemoryBlock before;
    ASSERT_TRUE(file.loadFileAsData(before));
    ASSERT_TRUE(file.setReadOnly(true));
    EditorSession session;
    juce::StringArray progress;
    session.onProgress = [&progress](const juce::String& text) { progress.add(text); };
    Outcome outcome;
    session.open(file, recordInto(outcome));
    ASSERT_TRUE(uitest::pumpUntil([&] { return outcome.done; }));
    file.setReadOnly(false);
    ASSERT_TRUE(outcome.error.isEmpty()) << outcome.error;
    ASSERT_TRUE(session.track()->waveform.has_value());
    EXPECT_FALSE(a3t::readWaveform(file).has_value());
    juce::MemoryBlock after;
    ASSERT_TRUE(file.loadFileAsData(after));
    EXPECT_EQ(after, before);
    EXPECT_TRUE(progress.joinIntoString("\n").containsIgnoreCase("not stored")) << progress.joinIntoString("\n");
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
    EXPECT_EQ(session.transport().sourceCount(), 2);
}

TEST(EditorSession, ModeSwitchChangesTheSourcesAndKeepsThePosition)
{
    tiny::TempDir temp;
    const auto file = tiny::write(temp.dir, "modes");
    EditorSession session;
    Outcome outcome;
    session.open(file, recordInto(outcome));
    ASSERT_TRUE(uitest::pumpUntil([&] { return outcome.done; }));
    ASSERT_EQ(session.transport().sourceCount(), 4);

    session.transport().seekFrames(22050);
    session.transport().play();
    render(session);
    const auto position = session.transport().positionFrames();
    EXPECT_GT(position, 22050);

    Outcome switched;
    session.setMode(StripMode::original, recordInto(switched));
    EXPECT_EQ(session.mode(), StripMode::original);
    ASSERT_TRUE(uitest::pumpUntil([&] { return switched.done; }));
    EXPECT_TRUE(switched.error.isEmpty()) << switched.error;
    EXPECT_EQ(session.transport().sourceCount(), 1);
    EXPECT_EQ(session.playingMode(), StripMode::original);
    EXPECT_EQ(session.transport().positionFrames(), position);
    EXPECT_TRUE(session.transport().playing());

    Outcome back;
    session.setMode(StripMode::stems, recordInto(back));
    ASSERT_TRUE(uitest::pumpUntil([&] { return back.done; }));
    EXPECT_EQ(session.transport().sourceCount(), 4);
    EXPECT_EQ(session.transport().positionFrames(), position);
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
    EXPECT_EQ(session.transport().sourceCount(), 4);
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
    EXPECT_EQ(session.transport().sourceCount(), 1);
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
    EXPECT_EQ(session.transport().sourceCount(), 1);
    EXPECT_EQ(session.transport().lengthFrames(), 11025);
    ASSERT_TRUE(session.track()->waveform.has_value()) << "computed in memory";
    EXPECT_EQ(session.track()->waveform->tracks, 1);

    Outcome refused;
    session.setMode(StripMode::stems, recordInto(refused));
    ASSERT_TRUE(uitest::pumpUntil([&] { return refused.done; }));
    EXPECT_TRUE(refused.error.contains("original only")) << refused.error;
    EXPECT_EQ(session.mode(), StripMode::original);
    EXPECT_EQ(session.transport().sourceCount(), 1);
}

// An .a3mkv built from stems alone has a silent track 0: the Original would play silence and show a
// flat strip. The session plays its stems in either mode and refuses the switch to the original.
TEST(EditorSession, AFileWithoutAnOriginalPlaysItsStems)
{
    tiny::TempDir temp;
    tiny::Spec spec;
    spec.noOriginal = true;
    const auto file = tiny::write(temp.dir, "stemsonly", spec);
    EditorSession session;
    session.setMode(StripMode::original);
    Outcome outcome;
    session.open(file, recordInto(outcome));
    ASSERT_TRUE(uitest::pumpUntil([&] { return outcome.done; }));
    ASSERT_TRUE(outcome.error.isEmpty()) << outcome.error;
    ASSERT_NE(session.track(), nullptr);
    EXPECT_FALSE(session.track()->hasOriginal());
    EXPECT_EQ(session.mode(), StripMode::stems);
    EXPECT_EQ(session.playingMode(), StripMode::stems);
    EXPECT_EQ(session.transport().sourceCount(), 4);

    Outcome refused;
    session.setMode(StripMode::original, recordInto(refused));
    ASSERT_TRUE(uitest::pumpUntil([&] { return refused.done; }));
    EXPECT_TRUE(refused.error.contains("no original")) << refused.error;
    EXPECT_EQ(session.mode(), StripMode::stems);
    EXPECT_EQ(session.transport().sourceCount(), 4);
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
    EXPECT_EQ(session.transport().sourceCount(), 4);
}

// Review Focus 5 (S3): what PlaybackEngine did, the deck does.
namespace
{
std::vector<float> leftOf(EditorSession& session, int blocks)
{
    deckplay::prepare(session);
    EXPECT_TRUE(deckplay::ready(session));
    std::vector<float> left;
    juce::AudioBuffer<float> buffer(2, 512);
    for (int i = 0; i < blocks; ++i)
    {
        session.decks().getNextAudioBlock(juce::AudioSourceChannelInfo(buffer));
        left.insert(left.end(), buffer.getReadPointer(0), buffer.getReadPointer(0) + 512);
    }
    return left;
}

double hertzOf(const std::vector<float>& samples)
{
    int crossings = 0;
    for (size_t i = 1; i < samples.size(); ++i)
        crossings += (samples[i - 1] < 0.0f && samples[i] >= 0.0f) ? 1 : 0;
    return crossings * 44100.0 / (double)samples.size();
}
} // namespace

TEST(EditorSession, AnOriginalOnlyTrackPlays)
{
    tiny::TempDir temp;
    EditorSession session;
    Outcome outcome;
    session.open(plainWav(temp.dir), recordInto(outcome));
    ASSERT_TRUE(uitest::pumpUntil([&] { return outcome.done; }));
    ASSERT_TRUE(outcome.error.isEmpty()) << outcome.error;
    session.transport().play();
    const auto left = leftOf(session, 8);
    float peak = 0.0f;
    for (auto x : left)
        peak = std::max(peak, std::abs(x));
    EXPECT_NEAR(peak, 0.3f, 0.01f) << "the plain file, as it is";
}

TEST(EditorSession, TheOriginalOfAnA3mkvIsItsTrackZero)
{
    tiny::TempDir temp;
    tiny::Spec spec;
    spec.seconds = 3.0;
    EditorSession session;
    Outcome outcome;
    session.open(tiny::write(temp.dir, "original", spec), recordInto(outcome));
    ASSERT_TRUE(uitest::pumpUntil([&] { return outcome.done; }));
    Outcome switched;
    session.setMode(StripMode::original, recordInto(switched));
    ASSERT_TRUE(uitest::pumpUntil([&] { return switched.done; }));
    ASSERT_TRUE(switched.error.isEmpty()) << switched.error;
    session.transport().play();
    EXPECT_NEAR(hertzOf(leftOf(session, 40)), 220.0, 5.0) << "track 0's sine (tiny::sample), not the stems' sum";
    EXPECT_FALSE(session.transport().previewApplies()) << "the original plays plain";
}

TEST(EditorSession, TheEndStopsTheDeck)
{
    tiny::TempDir temp;
    EditorSession session;
    Outcome outcome;
    session.open(tiny::write(temp.dir, "end"), recordInto(outcome)); // 2 s
    ASSERT_TRUE(uitest::pumpUntil([&] { return outcome.done; }));
    session.transport().seekFrames(2 * 44100 - 1000);
    session.transport().play();
    leftOf(session, 8);
    EXPECT_FALSE(session.transport().playing()) << "it stops by itself";
    EXPECT_EQ(session.transport().positionFrames(), 2 * 44100);
}

// After a save of the track's fields or grid the deck takes the file's new data without loading the audio again.
TEST(EditorSession, UpdateTrackTakesTheSameFileOnly)
{
    tiny::TempDir temp;
    const auto file = tiny::write(temp.dir, "update");
    const auto other = tiny::write(temp.dir, "other");
    EditorSession session;
    Outcome outcome;
    session.open(file, recordInto(outcome));
    ASSERT_TRUE(uitest::pumpUntil([&] { return outcome.done; }));
    const auto generation = session.decks().deck(0).loadGeneration();

    auto updated = std::make_shared<LoadedTrack>(*session.track());
    updated->open.data.track.title = "Saved";
    EXPECT_TRUE(session.updateTrack(0, updated));
    EXPECT_EQ(session.track()->open.data.track.title, "Saved");
    EXPECT_EQ(session.decks().deck(0).loadGeneration(), generation) << "nothing loaded again";

    auto stranger = std::make_shared<LoadedTrack>(*session.track());
    stranger->file = other;
    EXPECT_FALSE(session.updateTrack(0, stranger));
    EXPECT_FALSE(session.updateTrack(1, updated)) << "deck B holds nothing";
    EXPECT_EQ(session.track()->file, file);
}

// The ORIGINAL <-> STEMS switch while a device plays the decks: the deck changes sets at the frame that plays,
// crossfaded (a3-deck's StemDeckPlayer::switchTo), never a pause, a reload or a jump.
namespace
{
// Opens a 6 s track, plays it from 1 s for a few blocks through the decks (a device's part).
std::unique_ptr<EditorSession> playing(tiny::TempDir& temp, const juce::String& name)
{
    tiny::Spec spec;
    spec.seconds = 6.0;
    auto session = std::make_unique<EditorSession>();
    Outcome outcome;
    session->open(tiny::write(temp.dir, name, spec), recordInto(outcome));
    EXPECT_TRUE(uitest::pumpUntil([&] { return outcome.done; }));
    EXPECT_TRUE(outcome.error.isEmpty()) << outcome.error;
    session->transport().seekFrames(44100);
    session->transport().play();
    render(*session, 8);
    return session;
}

void renderInto(EditorSession& session, int blocks, std::vector<float>& left)
{
    juce::AudioBuffer<float> buffer(2, 512);
    for (int i = 0; i < blocks; ++i)
    {
        session.decks().getNextAudioBlock(juce::AudioSourceChannelInfo(buffer));
        left.insert(left.end(), buffer.getReadPointer(0), buffer.getReadPointer(0) + 512);
    }
}

// The quietest stretch of `window` frames: a gap shows as zero (the tracks' sines beat, so music dips, but not to 0).
float quietestWindow(const std::vector<float>& left, size_t window = 64)
{
    float quietest = 1.0f;
    for (size_t at = 0; at + window <= left.size(); at += window)
    {
        double sum = 0.0;
        for (size_t i = at; i < at + window; ++i)
            sum += (double)left[i] * left[i];
        quietest = std::min(quietest, (float)std::sqrt(sum / (double)window));
    }
    return quietest;
}

// The selected deck renders until its player took the switch, at most `blocks` blocks.
int renderUntilSwitched(EditorSession& session, int switchesBefore, std::vector<float>& left, int blocks = 200)
{
    const auto& player = session.transport().deck().player();
    for (int i = 0; i < blocks; ++i)
    {
        if (player.switches() > switchesBefore)
            return i;
        renderInto(session, 1, left);
        juce::Thread::sleep(1); // the decode runs on its own threads meanwhile
    }
    return -1;
}
} // namespace

TEST(EditorSession, AModeSwitchWhilePlayingHasNoGapAndNoJump)
{
    tiny::TempDir temp;
    auto session = playing(temp, "gapless");
    auto& player = session->transport().deck().player();
    const auto seeks = player.seeks();
    const auto generation = session->decks().deck(0).loadGeneration();
    const auto before = session->transport().positionFrames();

    Outcome switched;
    session->setMode(StripMode::original, recordInto(switched));
    ASSERT_TRUE(switched.done) << "the switch is asked for at once; the deck takes it when the set is decoded";
    EXPECT_TRUE(switched.error.isEmpty()) << switched.error;
    EXPECT_EQ(session->playingMode(), StripMode::original);

    std::vector<float> left;
    const auto blocks = renderUntilSwitched(*session, 0, left);
    ASSERT_GE(blocks, 0) << "the deck never took the switch";
    renderInto(*session, 8, left);

    EXPECT_GT(quietestWindow(left), 0.01f) << "no stretch of silence across the switch";
    EXPECT_EQ(player.seeks(), seeks) << "no jump";
    EXPECT_EQ(session->decks().deck(0).loadGeneration(), generation) << "nothing loaded again";
    EXPECT_NEAR((double)session->transport().positionFrames(), (double)(before + (juce::int64)left.size()), 8.0)
        << "it played on from where it was";
    EXPECT_TRUE(session->transport().playing());
    EXPECT_EQ(session->transport().sourceCount(), 1);
    EXPECT_FALSE(session->transport().previewApplies()) << "the original plays plain from the switch on";
}

TEST(EditorSession, AModeSwitchKeepsTheLoopAndTheCue)
{
    tiny::TempDir temp;
    auto session = playing(temp, "loop");
    auto& player = session->transport().deck().player();
    player.setQuantize(false);
    player.setCuePoint(0.5);
    player.setLoop(1.5, 2.5);
    std::vector<float> left;
    renderInto(*session, 4, left);

    session->setMode(StripMode::original);
    ASSERT_GE(renderUntilSwitched(*session, 0, left), 0);
    renderInto(*session, 200, left); // more than a pass of the loop

    ASSERT_TRUE(player.hasLoop());
    EXPECT_NEAR(player.getLoop().getStart(), 1.5, 1.0 / 44100.0);
    EXPECT_NEAR(player.getLoop().getEnd(), 2.5, 1.0 / 44100.0);
    EXPECT_DOUBLE_EQ(player.getCuePoint(), 0.5);
    EXPECT_GE(player.getPosition(), 1.5);
    EXPECT_LT(player.getPosition(), 2.5);

    session->setMode(StripMode::stems);
    ASSERT_GE(renderUntilSwitched(*session, 1, left), 0);
    EXPECT_TRUE(player.hasLoop()) << "and back";
    EXPECT_EQ(session->transport().sourceCount(), 4);
}

// Without a device (the decks never prepared) no block would take a switch: the deck reloads the other set at the
// same position, as before.
TEST(EditorSession, WithoutADeviceAModeSwitchReloads)
{
    tiny::TempDir temp;
    EditorSession session;
    Outcome outcome;
    session.open(tiny::write(temp.dir, "reload"), recordInto(outcome));
    ASSERT_TRUE(uitest::pumpUntil([&] { return outcome.done; }));
    ASSERT_FALSE(session.decks().prepared());
    const auto generation = session.decks().deck(0).loadGeneration();
    session.transport().seekFrames(30000);

    Outcome switched;
    session.setMode(StripMode::original, recordInto(switched));
    ASSERT_TRUE(uitest::pumpUntil([&] { return switched.done; }));
    EXPECT_TRUE(switched.error.isEmpty()) << switched.error;
    EXPECT_GT(session.decks().deck(0).loadGeneration(), generation) << "reloaded";
    EXPECT_EQ(session.transport().deck().player().switches(), 0);
    EXPECT_EQ(session.transport().positionFrames(), 30000);
}

// ---- the Auto-DJ's load (openStemsInto) ---------------------------------------------------------------------------

namespace
{
// Deck A plays the first file's original, the way a DJ left it; the second waits to be loaded onto deck B.
struct StemsLoad : ::testing::Test
{
    tiny::TempDir temp;
    juce::File first = tiny::write(temp.dir, "first"), second = tiny::write(temp.dir, "second");
    EditorSession session;
    Outcome loaded;

    StemsLoad()
    {
        Outcome outcome;
        session.setMode(StripMode::original);
        session.openInto(0, first, recordInto(outcome));
        EXPECT_TRUE(uitest::pumpUntil([&] { return outcome.done; }));
        EXPECT_EQ(session.playingMode(), StripMode::original);
    }

    void load(std::function<bool()> stillWanted = {})
    {
        session.openStemsInto(1, second, std::move(stillWanted), recordInto(loaded));
    }

    bool holds(int deck, const juce::File& file) const
    {
        const auto track = session.trackOf(deck);
        return track != nullptr && track->file == file;
    }
};
} // namespace

TEST_F(StemsLoad, TakesTheStemsAndLeavesTheDjsDeckAndModeAlone)
{
    load();
    EXPECT_TRUE(session.loading());
    EXPECT_TRUE(session.loadingStems());
    ASSERT_TRUE(uitest::pumpUntil([&] { return loaded.done; }));
    EXPECT_EQ(loaded.error, juce::String());
    EXPECT_TRUE(holds(1, second));
    EXPECT_EQ(session.modeFor(1), StripMode::stems) << "for its stems, although ORIGINAL is chosen";
    EXPECT_EQ(session.transport().selected(), 0);
    EXPECT_EQ(session.mode(), StripMode::original);
    EXPECT_FALSE(session.loading());

    Outcome again; // the user's next load is in the user's mode
    session.openInto(1, first, recordInto(again));
    ASSERT_TRUE(uitest::pumpUntil([&] { return again.done; }));
    EXPECT_EQ(session.modeFor(1), StripMode::original);
}

TEST_F(StemsLoad, AModeSwitchOnTheShownDeckDoesNotWaitForIt)
{
    load();
    Outcome switched;
    session.setMode(StripMode::stems, recordInto(switched));
    EXPECT_TRUE(switched.done) << "at once";
    EXPECT_EQ(session.playingMode(), StripMode::stems);
    ASSERT_TRUE(uitest::pumpUntil([&] { return loaded.done; }));
    session.transport().select(1);
    session.setMode(StripMode::original);
    EXPECT_EQ(session.modeFor(1), StripMode::original) << "S|O on the deck itself is the user's";
}

TEST_F(StemsLoad, NotWantedAnyMoreItLeavesTheDeckAndSaysNothing)
{
    load([] { return false; });
    ASSERT_TRUE(uitest::pumpUntil([&] { return !session.loading(); }));
    EXPECT_FALSE(loaded.done);
    EXPECT_EQ(session.trackOf(1), nullptr);
}

TEST_F(StemsLoad, TheUsersLoadCancelsIt)
{
    load();
    Outcome users;
    session.openInto(0, second, recordInto(users));
    EXPECT_FALSE(session.loadingStems());
    session.cancelStemsLoad(); // the user's is not the Auto-DJ's to cancel
    ASSERT_TRUE(uitest::pumpUntil([&] { return users.done; }));
    EXPECT_TRUE(holds(0, second));
    EXPECT_FALSE(loaded.done);
    EXPECT_EQ(session.trackOf(1), nullptr);

    load();
    session.cancelStemsLoad();
    EXPECT_FALSE(session.loading());
}

TEST_F(StemsLoad, TheTrackCarriesItsStoredLevels)
{
    eventrules::Windows windows;
    for (auto& stem : windows.level)
        stem = {-90, -90, -90, -90, -90, -20, -20, -20, -20, -20, -20, -20, -20, -20, -20, -20, -20, -90, -90, -90};
    windows.bright = windows.level;
    const auto track = loadTrack(second).track;
    ASSERT_NE(track, nullptr);
    const auto error = stemlevels::write(stemSetFor(*track, StripMode::stems), windows,
                                         [](const juce::File& file, const std::string& document) {
                                             return levelsinfile::store(file, document, [] { return juce::String(); });
                                         });
    ASSERT_EQ(error, juce::String());
    load();
    ASSERT_TRUE(uitest::pumpUntil([&] { return loaded.done; }));
    const auto levels = session.trackOf(1)->levels;
    ASSERT_NE(levels, nullptr);
    EXPECT_NEAR(levels->envelopes[0].levelAt(1.0), 0.1f, 1.0e-3f);
    ASSERT_TRUE(levels->audible);
    EXPECT_NEAR(levels->audible->start, 0.5, 0.11);
    EXPECT_NEAR(levels->audible->end, 1.7, 0.11);
    EXPECT_EQ(session.trackOf(0)->levels, nullptr) << "a track that was never analysed";
}

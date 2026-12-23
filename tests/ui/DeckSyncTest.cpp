// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "ui/DeckSync.h"
#include "ui/DeckSets.h"
#include "MessagePump.h"
#include "TinyA3mkv.h"

#include <gtest/gtest.h>

#include <cmath>

// SYNC on a DeckEngine's two decks, played through blocks as a device plays them (step 2 of the plan
// tunes-tempo-sync-master): small generated sets, A at 120 BPM, B at 126, C without a grid.
namespace
{
constexpr double rate = 44100.0;
constexpr int block = 256;

struct DeckSyncTest : ::testing::Test
{
    tiny::TempDir temp;
    juce::File song120 = tiny::write(temp.dir, "a", spec(120.0, true));
    juce::File song126 = tiny::write(temp.dir, "b", spec(126.0, true));
    juce::File noGrid = tiny::write(temp.dir, "c", spec(120.0, false));
    DeckEngine engine;
    DeckSync deckSync{engine};

    static tiny::Spec spec(double bpm, bool grid)
    {
        tiny::Spec s;
        s.stems = 2;
        s.seconds = 12.0;
        s.waveform = false;
        s.bpm = bpm;
        s.grid = grid;
        s.silent = !grid; // nothing for the background analysis to find a grid in
        return s;
    }

    static StemSet setOf(const juce::File& file)
    {
        const auto loaded = loadTrack(file);
        EXPECT_NE(loaded.track, nullptr) << loaded.error;
        return loaded.track != nullptr ? stemSetFor(*loaded.track, StripMode::stems) : StemSet{};
    }

    DeckSyncTest() { engine.prepareToPlay(block, rate); }

    ~DeckSyncTest() override
    {
        for (int d = 0; d < DeckEngine::decks; ++d)
            player(d).pause();
    }

    StemDeckPlayer& player(int deck) { return engine.deck(deck).player(); }

    void load(int deck, const juce::File& file)
    {
        ASSERT_EQ(engine.load(deck, setOf(file)), juce::String());
        ASSERT_TRUE(uitest::pumpUntil([&] { return player(deck).isReady(); }));
        deckSync.trackLoaded(deck);
    }

    // `seconds` of audio, a sync step after every block (the window's timer runs at 60 Hz; a block of 256
    // is 5.8 ms: more often than that, which only makes the follow quicker).
    void play(double seconds)
    {
        juce::AudioBuffer<float> buffer(2, block);
        const auto blocks = (int)std::ceil(seconds * rate / block);
        for (int b = 0; b < blocks; ++b)
        {
            engine.getNextAudioBlock(juce::AudioSourceChannelInfo(buffer));
            deckSync.tick(DeckSync::nowSeconds());
        }
    }

    // How far apart the two decks' beats are, in beats (-0.5 .. 0.5).
    double phaseGap()
    {
        const auto a = player(0).getBeatGrid().beatsAt(player(0).getPosition());
        const auto b = player(1).getBeatGrid().beatsAt(player(1).getPosition());
        auto gap = (a - std::floor(a)) - (b - std::floor(b));
        return gap - std::round(gap);
    }
};
} // namespace

// B synced to A: B plays A's tempo (120 over its own 126) and falls into A's beat, under key lock (on by
// default in the window) as without it.
TEST_F(DeckSyncTest, ASyncedDeckTakesTheOthersTempoAndFallsIntoItsBeat)
{
    for (const auto keyLock : {false, true})
    {
        load(0, song120);
        load(1, song126);
        for (int d = 0; d < DeckEngine::decks; ++d)
        {
            player(d).setKeyLock(keyLock);
            player(d).setSpeed(1.0);
        }
        player(0).setPosition(2.0);
        player(1).setPosition(3.2); // a third of a beat off A's
        player(0).play();
        player(1).play();
        play(0.2);
        ASSERT_GT(std::abs(phaseGap()), 0.1) << "off the beat before SYNC, key lock " << keyLock;
        ASSERT_TRUE(deckSync.pressSync(1));
        EXPECT_EQ(deckSync.follows(1), 0);
        const auto seeksBefore = player(1).seeks();
        play(1.5);
        EXPECT_LE(player(1).seeks() - seeksBefore, 2u)
            << "one jump into phase, not one per step while the stretchers' output catches up; key lock " << keyLock;
        EXPECT_NEAR(player(1).getSpeed(), 120.0 / 126.0, 1e-9) << "key lock " << keyLock;
        EXPECT_NEAR(phaseGap(), 0.0, 0.02) << "in A's beat, key lock " << keyLock;
        EXPECT_DOUBLE_EQ(player(0).getSpeed(), 1.0) << "the leader untouched";
        // A moves its fader: B follows.
        player(0).setSpeed(1.04);
        play(1.0);
        EXPECT_NEAR(player(1).getSpeed(), 120.0 * 1.04 / 126.0, 1e-9);
        EXPECT_NEAR(phaseGap(), 0.0, 0.02);
        ASSERT_FALSE(deckSync.pressSync(1)) << "pressed again: released";
        EXPECT_NEAR(player(1).getSpeed(), 120.0 * 1.04 / 126.0, 1e-9) << "the deck keeps its tempo";
        EXPECT_DOUBLE_EQ(player(1).getEffectiveRate(), player(1).getSpeed()) << "and loses the nudge";
    }
}

// The Auto-DJ says on or off, it does not press: saying it twice changes nothing.
TEST_F(DeckSyncTest, SetSyncedIsNoToggle)
{
    load(0, song120);
    load(1, song126);
    deckSync.setSynced(1, true);
    EXPECT_TRUE(deckSync.synced(1));
    deckSync.setSynced(1, true);
    EXPECT_TRUE(deckSync.synced(1));
    deckSync.setSynced(1, false);
    EXPECT_FALSE(deckSync.synced(1));
    deckSync.setSynced(1, false);
    EXPECT_FALSE(deckSync.synced(1));
    load(0, noGrid);
    deckSync.setSynced(1, true);
    EXPECT_FALSE(deckSync.synced(1)) << "no grid to follow";
}

// A seek on a synced deck: it jumps back into the beat (more than 50 ms off).
TEST_F(DeckSyncTest, ASeekOnASyncedDeckFallsBackIntoTheBeat)
{
    load(0, song120);
    load(1, song126);
    player(0).setPosition(2.0);
    player(1).setPosition(2.0);
    player(0).play();
    player(1).play();
    ASSERT_TRUE(deckSync.pressSync(1));
    play(1.0);
    ASSERT_NEAR(phaseGap(), 0.0, 0.02);
    player(1).setPosition(player(1).getPosition() + 0.2); // a manual seek, 0.42 of B's beat
    play(0.05);
    play(0.5);
    EXPECT_NEAR(phaseGap(), 0.0, 0.02);
}

// SYNC needs a grid on both decks: refused, and why, with one missing; a new track without a grid drops
// it, one with a grid keeps it.
TEST_F(DeckSyncTest, SyncNeedsBothGridsAndANewTrackKeepsItOnlyWithAGrid)
{
    load(0, song120);
    load(1, noGrid);
    EXPECT_TRUE(deckSync.syncWhy(1).isNotEmpty());
    EXPECT_FALSE(deckSync.pressSync(1));
    EXPECT_FALSE(deckSync.synced(1));
    EXPECT_FALSE(deckSync.pressSync(0)) << "the other deck lacks it: refused too";

    load(1, song126);
    EXPECT_TRUE(deckSync.syncWhy(1).isEmpty());
    ASSERT_TRUE(deckSync.pressSync(1));
    load(1, song120);
    EXPECT_TRUE(deckSync.synced(1)) << "a new track with a grid keeps SYNC";
    load(1, noGrid);
    EXPECT_FALSE(deckSync.synced(1)) << "one without a grid drops it";
    EXPECT_DOUBLE_EQ(player(1).getEffectiveRate(), player(1).getSpeed());
}

// MASTER (step 3): the only playing deck becomes master; a synced deck follows the master, also the deck synced
// first; SYNC on the master does nothing; pressed on the master, MASTER is off; a master that stops while the
// other plays hands over.
TEST_F(DeckSyncTest, ASyncedDeckFollowsTheMaster)
{
    load(0, song120);
    load(1, song126);
    player(0).play();
    play(0.05);
    EXPECT_EQ(deckSync.master(), 0) << "the only deck playing";
    player(1).play();
    ASSERT_TRUE(deckSync.pressSync(0));
    ASSERT_TRUE(deckSync.pressSync(1));
    play(0.2);
    EXPECT_DOUBLE_EQ(player(0).getSpeed(), 1.0) << "SYNC on the master does nothing";
    EXPECT_NEAR(player(1).getSpeed(), 120.0 / 126.0, 1e-9) << "B follows the master";
    EXPECT_FALSE(deckSync.follows(0).has_value());
    EXPECT_EQ(deckSync.follows(1), 0);

    deckSync.pressMaster(1);
    EXPECT_EQ(deckSync.master(), 1);
    player(1).setSpeed(1.0);
    play(0.2);
    EXPECT_NEAR(player(0).getSpeed(), 126.0 / 120.0, 1e-9) << "A, synced first, follows B, the master now";
    EXPECT_EQ(deckSync.follows(0), 1);

    deckSync.pressMaster(1);
    EXPECT_EQ(deckSync.master(), -1) << "pressed on the master: off";
    play(0.1);
    EXPECT_EQ(deckSync.master(), -1) << "and off it stays while both play";

    deckSync.pressMaster(0);
    player(0).pause();
    play(0.05);
    EXPECT_EQ(deckSync.master(), 1) << "the master stopped while B plays: B";
}

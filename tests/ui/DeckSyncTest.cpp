// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "ui/BeatJump.h"
#include "ui/DeckSync.h"
#include "ui/DeckTransport.h"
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

    // B `seconds` behind A at the same tempo, both playing.
    void playApart(double seconds)
    {
        load(0, song120);
        load(1, song120);
        player(0).setPosition(1.0);
        player(1).setPosition(1.0 - seconds);
        player(0).play();
        player(1).play();
        play(0.1);
    }
};

constexpr auto slower = pitchbend::Direction::slower, faster = pitchbend::Direction::faster;
constexpr double fiveMs = 0.005 * 120.0 / 60.0; // in beats at 120 BPM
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

// A beat jump on the follower, then on the leader: whole beats, so SYNC has nothing to correct.
TEST_F(DeckSyncTest, ABeatJumpKeepsSyncWithoutAPhaseJump)
{
    for (const auto keyLock : {false, true})
    {
        load(0, song120);
        load(1, song126);
        for (int d = 0; d < DeckEngine::decks; ++d)
        {
            player(d).setKeyLock(keyLock);
            player(d).setPosition(1.0);
            player(d).play();
        }
        ASSERT_TRUE(deckSync.pressSync(1));
        play(2.0);
        ASSERT_NEAR(phaseGap(), 0.0, 0.02);
        for (const auto jumping : {1, 0})
        {
            const auto seeks = player(1).seeks() + (jumping == 1 ? 1u : 0u);
            auto& deck = player(jumping);
            const auto shift = beatjump::shiftSeconds({deck.getPosition(), deck.getLength(), deck.getBeatGrid().bpm, {}},
                                                      beatjump::Direction::forward, 4);
            ASSERT_TRUE(shift.has_value());
            DeckTransport::seekPlayerToSeconds(deck, deck.getPosition() + *shift);
            for (int step = 0; step < 100; ++step)
            {
                play(0.01);
                ASSERT_NEAR(player(1).getEffectiveRate() / player(1).getSpeed(), 1.0, 0.021) << jumping << ", key lock " << keyLock;
            }
            EXPECT_EQ(player(1).seeks(), seeks) << "no correcting jump, deck " << jumping << ", key lock " << keyLock;
            EXPECT_NEAR(phaseGap(), 0.0, 0.02) << jumping << ", key lock " << keyLock;
        }
        ASSERT_FALSE(deckSync.pressSync(1));
    }
}

// A loop shorter than a beat (÷2 goes down to a quarter) comes round within the beat: SYNC measures against the loop's own
// length. Against the beat it jumped at every step of the half that is not there. On the follower as on the leader.
TEST_F(DeckSyncTest, ALoopShorterThanABeatKeepsSyncWithoutJumps)
{
    for (const auto keyLock : {false, true})
        for (const auto looping : {1, 0})
            for (const auto beats : {0.5, 0.25})
            {
                const auto where = juce::String(looping) + ", " + juce::String(beats) + " beats, key lock " + (keyLock ? "on" : "off");
                load(0, song120);
                load(1, song126);
                for (int d = 0; d < DeckEngine::decks; ++d)
                {
                    player(d).setKeyLock(keyLock);
                    player(d).setPosition(1.0);
                    player(d).play();
                }
                ASSERT_TRUE(deckSync.pressSync(1));
                play(2.0);
                ASSERT_NEAR(phaseGap(), 0.0, 0.02) << where;
                auto& deck = player(looping);
                const auto grid = deck.getBeatGrid();
                const auto in = grid.firstBeat + std::ceil(grid.beatsAt(deck.getPosition())) * grid.beatLength();
                deck.resizeLoop(in, in + beats * grid.beatLength());
                const auto seeks = player(1).seeks();
                play(2.0);
                EXPECT_EQ(player(1).seeks(), seeks) << "no correcting jump, deck " << where;
                EXPECT_TRUE(deck.hasLoop());
                const auto gap = phaseGap() - beats * std::round(phaseGap() / beats);
                EXPECT_NEAR(gap, 0.0, 0.03) << where;
                ASSERT_FALSE(deckSync.pressSync(1));
            }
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

// ---- The bend keys ----

TEST_F(DeckSyncTest, ReleaseRestoresTheExactRate)
{
    load(0, song120);
    player(0).setSpeed(1.03);
    deckSync.bend(0, faster, true);
    EXPECT_DOUBLE_EQ(player(0).getPitchBend(), 1.04) << "4 % at first";
    EXPECT_DOUBLE_EQ(player(0).getSpeed(), 1.03) << "the pot's tempo stands";
    deckSync.bend(0, faster, false);
    EXPECT_EQ(player(0).getPitchBend(), 1.0) << "exactly";
    EXPECT_EQ(player(0).getEffectiveRate(), 1.03);
    deckSync.bend(0, slower, true, 8);
    EXPECT_DOUBLE_EQ(player(0).getPitchBend(), 0.92) << "the size chosen";
    deckSync.bend(0, slower, false, 8);
    EXPECT_EQ(player(0).getPitchBend(), 1.0);
    EXPECT_EQ(player(1).getPitchBend(), 1.0) << "the other deck untouched";
}

TEST_F(DeckSyncTest, TheWonPhaseStaysAfterTheRelease)
{
    for (const auto keyLock : {false, true})
    {
        for (int d = 0; d < DeckEngine::decks; ++d)
            player(d).setKeyLock(keyLock);
        playApart(0.030);
        const auto before = phaseGap();
        deckSync.bend(1, faster, true);
        play(0.5);
        deckSync.bend(1, faster, false);
        play(0.1);
        const auto won = phaseGap();
        EXPECT_NEAR(before - won, 0.5 * 0.04 * 2.0, 0.004) << "4 % of half a second, in beats; key lock " << keyLock;
        play(5.0);
        EXPECT_NEAR(phaseGap(), won, 0.002) << "key lock " << keyLock;
        for (int d = 0; d < DeckEngine::decks; ++d)
            player(d).pause();
    }
}

TEST_F(DeckSyncTest, AFollowerCannotBendASyncedLeaderCan)
{
    load(0, song120);
    load(1, song126);
    player(0).play();
    play(0.05); // A leads
    player(1).play();
    ASSERT_TRUE(deckSync.pressSync(0));
    ASSERT_TRUE(deckSync.pressSync(1));
    play(0.1);
    ASSERT_EQ(deckSync.follows(1), 0);
    deckSync.bend(1, faster, true);
    EXPECT_EQ(player(1).getPitchBend(), 1.0) << "the follower";
    ASSERT_TRUE(deckSync.synced(0));
    deckSync.bend(0, faster, true);
    play(0.1);
    EXPECT_DOUBLE_EQ(player(0).getPitchBend(), 1.04) << "synced, but it leads";
}

// SYNC pressed while the key is held: SYNC takes over, and the key's release changes nothing. Near the beat it glides
// in, far off it jumps once.
TEST_F(DeckSyncTest, SyncDuringABendEndsIt)
{
    struct Case
    {
        double apart;
        unsigned jumps;
    };
    for (const auto& c : {Case{0.020, 0}, Case{0.100, 1}})
    {
        playApart(c.apart);
        deckSync.bend(1, slower, true);
        play(0.1);
        ASSERT_DOUBLE_EQ(player(1).getPitchBend(), 0.96);
        const auto seeks = player(1).seeks();
        ASSERT_TRUE(deckSync.pressSync(1));
        EXPECT_EQ(player(1).getPitchBend(), 1.0) << "at once, " << c.apart;
        play(2.5);
        EXPECT_EQ(player(1).seeks() - seeks, c.jumps) << c.apart;
        EXPECT_NEAR(phaseGap(), 0.0, fiveMs) << c.apart;
        const auto rateBefore = player(1).getEffectiveRate();
        deckSync.bend(1, slower, false);
        EXPECT_EQ(player(1).getEffectiveRate(), rateBefore) << "the later release, " << c.apart;
        ASSERT_FALSE(deckSync.pressSync(1));
        play(0.05);
        EXPECT_EQ(player(1).getPitchBend(), 1.0) << "and SYNC off again brings no bend back, " << c.apart;
        for (int d = 0; d < DeckEngine::decks; ++d)
            player(d).pause();
    }
}

TEST_F(DeckSyncTest, TheAutoDjsFollowAndAMasterChangeEndTheNewFollowersBend)
{
    load(0, song120);
    load(1, song126);
    player(0).play();
    player(1).play();
    deckSync.bend(1, faster, true);
    deckSync.setSynced(1, true);
    play(0.02);
    EXPECT_EQ(player(1).getPitchBend(), 1.0) << "the Auto-DJ";

    ASSERT_TRUE(deckSync.pressSync(0));
    deckSync.pressMaster(0);
    play(0.02);
    ASSERT_FALSE(deckSync.follows(0));
    deckSync.bend(0, slower, true);
    ASSERT_DOUBLE_EQ(player(0).getPitchBend(), 0.96);
    deckSync.pressMaster(1);
    play(0.02);
    ASSERT_EQ(deckSync.follows(0), 1);
    EXPECT_EQ(player(0).getPitchBend(), 1.0) << "B is the master now";

    // The master stops: the other deck leads without a press.
    deckSync.bend(1, faster, true);
    ASSERT_DOUBLE_EQ(player(1).getPitchBend(), 1.04);
    player(1).pause();
    play(0.02);
    ASSERT_EQ(deckSync.follows(1), 0);
    EXPECT_EQ(player(1).getPitchBend(), 1.0) << "the master stopped";
}

TEST_F(DeckSyncTest, TheFollowerGoesWithTheLeadersBend)
{
    for (const auto percent : {4, 8})
    {
        load(0, song120);
        load(1, song126);
        player(0).setPosition(1.0);
        player(1).setPosition(1.0);
        player(0).play();
        player(1).play();
        deckSync.setSynced(1, true);
        play(1.5);
        ASSERT_NEAR(phaseGap(), 0.0, fiveMs);
        const auto seeks = player(1).seeks();
        const auto speed = player(1).getSpeed();
        deckSync.bend(0, faster, true, percent);
        play(3.0);
        EXPECT_EQ(player(1).seeks(), seeks) << "no correcting jump, " << percent;
        EXPECT_NEAR(phaseGap(), 0.0, fiveMs) << percent;
        EXPECT_NEAR(player(1).getEffectiveRate() / speed, 1.0 + percent / 100.0, 0.005) << percent;
        EXPECT_EQ(player(1).getSpeed(), speed) << "its tempo stands, " << percent;
        deckSync.bend(0, faster, false, percent);
        play(0.5);
        EXPECT_EQ(player(1).seeks(), seeks) << percent;
        EXPECT_NEAR(player(1).getEffectiveRate() / speed, 1.0, 0.005) << percent;
        for (int d = 0; d < DeckEngine::decks; ++d)
            player(d).pause();
    }
}

TEST_F(DeckSyncTest, AStandingLeadersBendMovesNobody)
{
    load(0, song120);
    load(1, song126);
    deckSync.pressMaster(0);
    ASSERT_TRUE(deckSync.pressSync(1));
    deckSync.bend(0, faster, true);
    play(0.05);
    ASSERT_EQ(deckSync.follows(1), 0);
    EXPECT_EQ(player(1).getEffectiveRate(), player(1).getSpeed());
}

TEST_F(DeckSyncTest, TheKeyboardLostReleasesEveryBend)
{
    load(0, song120);
    load(1, song126);
    deckSync.bend(0, slower, true);
    deckSync.bend(1, faster, true);
    deckSync.releaseBends();
    for (int d = 0; d < DeckEngine::decks; ++d)
        EXPECT_EQ(player(d).getPitchBend(), 1.0) << d;
}

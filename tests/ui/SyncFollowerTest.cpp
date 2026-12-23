// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "ui/SyncFollower.h"

#include <gtest/gtest.h>

#include <cmath>

namespace
{
syncfollow::Deck deckAt(double bpm, double position = 0.0, double speed = 1.0, bool playing = true)
{
    syncfollow::Deck d;
    d.grid = {bpm, 0.0};
    d.position = position;
    d.speed = speed;
    d.effectiveRate = speed;
    d.playing = playing;
    return d;
}

// A follower synced to a leader, stepped once.
syncfollow::Action once(const syncfollow::Deck& follower, const syncfollow::Deck& leader)
{
    SyncFollower sync;
    EXPECT_TRUE(sync.engage(1, follower, leader));
    return sync.step(1, follower, leader);
}
} // namespace

// The tempo: the leader's as heard (its grid times its fader), over the follower's grid, times the
// multiple (half, same or double) that needs the smallest change.
TEST(SyncFollower, TheFollowerTakesTheLeadersTempoHalfOrDoubleWhereCloser)
{
    struct Row
    {
        double leaderBpm, leaderSpeed, followerBpm, speed;
        const char* why;
    };
    const Row rows[] = {
        {128.0, 1.0, 120.0, 128.0 / 120.0, "plain"},
        {128.0, 1.025, 128.0, 1.025, "the leader's fader counts"},
        {140.0, 1.0, 70.0, 1.0, "half: 70 against 140"},
        {70.0, 1.0, 140.0, 1.0, "double: 140 against 70"},
        {174.0, 1.0, 87.5, 174.0 / 2.0 / 87.5, "half, a little faster"},
        {100.0, 1.0, 128.0, 100.0 / 128.0, "same tempo is still closer than half or double"},
    };
    for (const auto& row : rows)
    {
        // The follower's fader off 0 % first, so every row's tempo is a change.
        const auto action = once(deckAt(row.followerBpm, 0.0, 0.9, false), deckAt(row.leaderBpm, 0.0, row.leaderSpeed));
        ASSERT_TRUE(action.speed.has_value()) << row.why;
        EXPECT_NEAR(*action.speed, row.speed, 1e-9) << row.why;
    }
    const auto same = once(deckAt(128.0, 0.0, 1.0, false), deckAt(128.0));
    EXPECT_FALSE(same.speed.has_value()) << "no change, no new tempo";
}

// The multiple is chosen once per SYNC: the leader's tempo moving later does not flip it to half or double.
TEST(SyncFollower, TheMultipleIsChosenOncePerSync)
{
    SyncFollower sync;
    auto follower = deckAt(140.0, 0.0, 1.0, false);
    ASSERT_TRUE(sync.engage(1, follower, deckAt(140.0)));
    sync.step(1, follower, deckAt(140.0));
    EXPECT_DOUBLE_EQ(sync.multiple(1), 1.0);
    const auto later = sync.step(1, follower, deckAt(80.0)); // half would be closer now
    ASSERT_TRUE(later.speed.has_value());
    EXPECT_NEAR(*later.speed, 80.0 / 140.0, 1e-9);
    sync.trackChanged(1);
    const auto newTrack = sync.step(1, follower, deckAt(80.0));
    ASSERT_TRUE(newTrack.speed.has_value());
    EXPECT_NEAR(*newTrack.speed, 160.0 / 140.0, 1e-9) << "a new track chooses again";
    sync.release(1);
    sync.engage(1, follower, deckAt(140.0));
    sync.step(1, follower, deckAt(140.0));
    EXPECT_DOUBLE_EQ(sync.multiple(1), 1.0) << "SYNC again chooses again";
}

// The phase, while both play: more than 50 ms off jumps into phase (by the beat's fraction, the short way
// round); closer is nudged, by at most 2 %.
TEST(SyncFollower, FarOffJumpsCloseIsNudgedAtMostTwoPercent)
{
    // 120 BPM: a beat is 0.5 s. The follower a quarter beat (125 ms) behind: a jump forward.
    const auto behind = once(deckAt(120.0, 10.0 - 0.125), deckAt(120.0, 10.0));
    ASSERT_TRUE(behind.jumpSeconds.has_value());
    EXPECT_NEAR(*behind.jumpSeconds, 0.125, 1e-9);
    EXPECT_DOUBLE_EQ(behind.nudge, 1.0);
    // A quarter beat ahead: back.
    const auto ahead = once(deckAt(120.0, 10.0 + 0.125), deckAt(120.0, 10.0));
    ASSERT_TRUE(ahead.jumpSeconds.has_value());
    EXPECT_NEAR(*ahead.jumpSeconds, -0.125, 1e-9);
    // Three quarters behind is a quarter ahead: the short way round.
    const auto round = once(deckAt(120.0, 10.0 - 0.375), deckAt(120.0, 10.0));
    ASSERT_TRUE(round.jumpSeconds.has_value());
    EXPECT_NEAR(*round.jumpSeconds, -0.125, 1e-9);
    // 30 ms behind: nudged faster, capped at 2 % (30 ms x 1.5 = 4.5 %).
    const auto capped = once(deckAt(120.0, 10.0 - 0.03), deckAt(120.0, 10.0));
    EXPECT_FALSE(capped.jumpSeconds.has_value());
    EXPECT_NEAR(capped.nudge, 1.02, 1e-9);
    // 10 ms ahead: nudged slower, 1.5 %.
    const auto close = once(deckAt(120.0, 10.0 + 0.01), deckAt(120.0, 10.0));
    EXPECT_FALSE(close.jumpSeconds.has_value());
    EXPECT_NEAR(close.nudge, 1.0 - 0.015, 1e-9);
    // In phase: nothing.
    const auto inPhase = once(deckAt(120.0, 12.0), deckAt(120.0, 10.0));
    EXPECT_FALSE(inPhase.jumpSeconds.has_value());
    EXPECT_DOUBLE_EQ(inPhase.nudge, 1.0);
}

// A jump is in the follower's beats: at half tempo the leader's beat is half the follower's.
TEST(SyncFollower, AJumpIsInTheFollowersOwnBeats)
{
    // Follower 70 BPM against a 140 BPM leader (multiple 0.5): the leader at beat 1 (0.43 s) is the
    // follower's beat 0.5; the follower at its beat 0.25 is a quarter of its beat (214 ms) behind.
    const auto beat70 = 60.0 / 70.0;
    const auto action = once(deckAt(70.0, 0.25 * beat70), deckAt(140.0, 60.0 / 140.0));
    ASSERT_TRUE(action.jumpSeconds.has_value());
    EXPECT_NEAR(*action.jumpSeconds, 0.25 * beat70, 1e-9);
}

// The leader standing (or the follower): only the tempo is followed, the phase left alone; a scratch too.
TEST(SyncFollower, OnlyTheTempoWhileEitherStandsOrScratches)
{
    const auto leaderStands = once(deckAt(120.0, 10.1), deckAt(126.0, 10.0, 1.0, false));
    ASSERT_TRUE(leaderStands.speed.has_value());
    EXPECT_NEAR(*leaderStands.speed, 1.05, 1e-9);
    EXPECT_FALSE(leaderStands.jumpSeconds.has_value());
    EXPECT_DOUBLE_EQ(leaderStands.nudge, 1.0);
    const auto followerStands = once(deckAt(120.0, 10.1, 1.0, false), deckAt(120.0, 10.0));
    EXPECT_FALSE(followerStands.jumpSeconds.has_value());
    auto scratching = deckAt(120.0, 10.0);
    scratching.scratching = true;
    const auto scratched = once(deckAt(120.0, 10.1), scratching);
    EXPECT_FALSE(scratched.jumpSeconds.has_value());
    EXPECT_DOUBLE_EQ(scratched.nudge, 1.0);
}

// SYNC needs a beat grid on both decks; without one it stays off and says why.
TEST(SyncFollower, SyncNeedsAGridOnBothDecks)
{
    syncfollow::Deck noGrid;
    EXPECT_TRUE(syncfollow::whyNot(deckAt(120.0), deckAt(128.0)).isEmpty());
    EXPECT_TRUE(syncfollow::whyNot(noGrid, deckAt(128.0)).isNotEmpty());
    EXPECT_TRUE(syncfollow::whyNot(deckAt(120.0), noGrid).isNotEmpty());
    EXPECT_NE(syncfollow::whyNot(noGrid, deckAt(128.0)), syncfollow::whyNot(deckAt(120.0), noGrid)) << "it says which deck lacks it";
    SyncFollower sync;
    EXPECT_FALSE(sync.engage(0, noGrid, deckAt(128.0)));
    EXPECT_FALSE(sync.synced(0));
    const auto nothing = sync.step(0, noGrid, deckAt(128.0));
    EXPECT_FALSE(nothing.speed.has_value());
    EXPECT_FALSE(nothing.jumpSeconds.has_value());
}

// The deck followed is the other one; with both synced the newer follows and the older holds, so the two
// never chase each other. Released, a deck follows nobody.
TEST(SyncFollower, TheOtherDeckLeadsAndOfTwoSyncedTheNewerFollows)
{
    SyncFollower sync;
    EXPECT_FALSE(sync.leaderOf(0).has_value());
    ASSERT_TRUE(sync.engage(0, deckAt(120.0), deckAt(128.0)));
    EXPECT_EQ(sync.leaderOf(0), 1);
    ASSERT_TRUE(sync.engage(1, deckAt(128.0), deckAt(120.0)));
    EXPECT_EQ(sync.leaderOf(1), 0) << "the newer follows";
    EXPECT_FALSE(sync.leaderOf(0).has_value()) << "the older holds";
    sync.release(1);
    EXPECT_EQ(sync.leaderOf(0), 1);
    EXPECT_FALSE(sync.leaderOf(1).has_value());
}

// With a master (step 3): a synced deck follows the master; SYNC on the master itself does nothing (it leads),
// whichever was synced first; without a master the newer follows the older, as before.
TEST(SyncFollower, AMasterLeadsAndSyncOnTheMasterDoesNothing)
{
    SyncFollower sync;
    ASSERT_TRUE(sync.engage(0, deckAt(120.0), deckAt(128.0)));
    ASSERT_TRUE(sync.engage(1, deckAt(128.0), deckAt(120.0)));
    EXPECT_FALSE(sync.leaderOf(0, 0).has_value()) << "the master leads";
    EXPECT_EQ(sync.leaderOf(1, 0), 0);
    EXPECT_EQ(sync.leaderOf(0, 1), 1) << "the older follows a master pressed on the newer";
    EXPECT_FALSE(sync.leaderOf(1, 1).has_value());
    EXPECT_EQ(sync.leaderOf(1, -1), 0) << "no master: the newer follows";
    EXPECT_FALSE(sync.leaderOf(0, -1).has_value());
    sync.release(1);
    EXPECT_FALSE(sync.leaderOf(1, 0).has_value()) << "not synced: nobody";
}

// A loop of halves or quarters of a beat comes round within the beat: only its place in the half or quarter is held.
TEST(SyncFollower, WhileOneLoopsUnderABeatThePhaseIsTheLoops)
{
    EXPECT_DOUBLE_EQ(syncfollow::phasePeriod(0.0), 1.0) << "no loop";
    EXPECT_DOUBLE_EQ(syncfollow::phasePeriod(4.0), 1.0);
    EXPECT_DOUBLE_EQ(syncfollow::phasePeriod(0.5), 0.5);
    EXPECT_DOUBLE_EQ(syncfollow::phasePeriod(1.5), 0.5) << "half a beat on at every pass";
    EXPECT_DOUBLE_EQ(syncfollow::phasePeriod(0.25), 0.25);
    EXPECT_DOUBLE_EQ(syncfollow::phasePeriod(1.37), 1.0) << "off the grid: the beat, as ever";

    auto follower = deckAt(120.0, 1.0);
    const auto leader = deckAt(120.0, 1.26); // 0.52 beats ahead
    ASSERT_TRUE(once(follower, leader).jumpSeconds.has_value());
    follower.loopBeats = 0.5;
    const auto action = once(follower, leader);
    EXPECT_FALSE(action.jumpSeconds.has_value());
    EXPECT_NEAR(action.nudge, 1.0 + 0.01 * 1.5, 1e-9) << "10 ms behind in the half";
    auto loopingLeader = leader;
    loopingLeader.loopBeats = 0.5;
    EXPECT_FALSE(once(deckAt(120.0, 1.0), loopingLeader).jumpSeconds.has_value());
    follower.position = 1.13; // a quarter beat off: outside, it jumps the short way
    const auto off = once(follower, deckAt(120.0, 1.0));
    ASSERT_TRUE(off.jumpSeconds.has_value());
    EXPECT_LE(std::abs(*off.jumpSeconds), 0.125 + 1e-9) << "at most half the loop";
}

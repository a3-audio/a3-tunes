// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "SyncFollower.h"

#include <FollowLeader.h>

#include <algorithm>
#include <cmath>

namespace syncfollow
{
juce::String whyNot(const Deck& self, const Deck& other)
{
    if (!self.grid.isValid())
        return "SYNC needs a beat grid: this deck's track has none";
    if (!other.grid.isValid())
        return "SYNC needs a beat grid on both decks: the other deck's track has none";
    return {};
}

double phasePeriod(double beats)
{
    constexpr double tolerance = 1e-3; // a loop's edges are rounded to frames
    for (const auto period : {1.0, 0.5, 0.25})
        if (const auto count = beats / period; std::abs(count - std::round(count)) * period < tolerance)
            return period;
    return 1.0;
}
} // namespace syncfollow

namespace
{
// The follower's phase with its error against the leader's taken within `period`: the short way round the loop.
double withinPeriod(double leaderBeats, double followerBeats, double period)
{
    const auto error = leaderBeats - followerBeats;
    return leaderBeats - (error - period * std::round(error / period));
}
} // namespace

bool SyncFollower::engage(int deck, const syncfollow::Deck& self, const syncfollow::Deck& other)
{
    if (syncfollow::whyNot(self, other).isNotEmpty())
        return false;
    on[(size_t)deck] = true;
    multiples[(size_t)deck] = 0.0;
    since[(size_t)deck] = ++presses;
    return true;
}

void SyncFollower::release(int deck)
{
    on[(size_t)deck] = false;
    multiples[(size_t)deck] = 0.0;
}

void SyncFollower::trackChanged(int deck)
{
    // Its own multiple, and that of the deck following it: both are against this track's tempo.
    multiples[(size_t)deck] = 0.0;
    multiples[(size_t)(1 - deck)] = 0.0;
}

std::optional<int> SyncFollower::leaderOf(int deck, int master) const
{
    const auto other = 1 - deck;
    if (!on[(size_t)deck] || master == deck)
        return std::nullopt; // not synced, or it leads: SYNC on the master does nothing
    if (master == other)
        return other;
    if (on[(size_t)other] && since[(size_t)other] > since[(size_t)deck])
        return std::nullopt; // the other was synced later: it follows this one, this one holds
    return other;
}

syncfollow::Action SyncFollower::step(int deck, const syncfollow::Deck& self, const syncfollow::Deck& leader)
{
    syncfollow::Action action;
    if (!on[(size_t)deck] || syncfollow::whyNot(self, leader).isNotEmpty())
        return action;

    FollowInput in;
    in.leaderBpm = leader.grid.bpm * leader.speed;
    in.leaderBeatPhase = leader.grid.beatsAt(leader.position);
    in.leaderPlaying = leader.playing;
    in.followerGridBpm = self.grid.bpm;
    in.followerBeatPhase = self.grid.beatsAt(self.position);
    in.followerSpeed = self.speed;
    in.followerEffectiveRate = self.effectiveRate;
    in.followerPlaying = self.playing;
    in.anyScratching = self.scratching || leader.scratching;
    in.multiple = multiples[(size_t)deck];
    in.alignBars = false; // beat and tempo only (decided 2026-12-09)

    auto out = followLeader(in);
    const auto period = std::min(syncfollow::phasePeriod(self.loopBeats), syncfollow::phasePeriod(leader.loopBeats * out.multiple));
    if (period < 1.0)
    {
        in.multiple = out.multiple;
        in.followerBeatPhase = withinPeriod(in.leaderBeatPhase * out.multiple, in.followerBeatPhase, period);
        out = followLeader(in);
    }
    multiples[(size_t)deck] = out.multiple;
    action.speed = out.tempo;
    if (out.jumpBeats)
        action.jumpSeconds = *out.jumpBeats * self.grid.beatLength();
    action.nudge = out.nudge;
    return action;
}

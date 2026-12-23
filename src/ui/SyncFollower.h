// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
// SYNC between Tunes' two decks (plan tunes-tempo-sync-master, step 2), local only: nothing goes out to
// Core, Motion or Pro DJ Link. Pure: which deck is synced, the half/same/double multiple it chose, and
// one follow step around a3-deck's followLeader (tempo incl. half/double; phase only while both play:
// more than 50 ms off jumps, closer is nudged by at most 2 %). Beat and tempo only, no bars (decided
// 2026-12-09). The window feeds it on a timer and applies what it returns to the follower's player.
#pragma once

#include <TempoAnalysis.h>

#include <juce_core/juce_core.h>

#include <array>
#include <optional>

namespace syncfollow
{
constexpr int decks = 2;

// A deck as the step sees it: its grid (none: invalid), where it is (track seconds, carried to now:
// positionAt), its tempo fader and the rate it plays at (nudge included).
struct Deck
{
    BeatGrid grid;
    double position = 0.0;
    double speed = 1.0;
    double effectiveRate = 1.0;
    bool playing = false;
    bool scratching = false;
    double loopBeats = 0.0; // the running loop's length on the grid; 0: none
};

// What of the beat two decks can be held to while one loops: a loop of whole beats leaves the beat (1), one of halves or
// quarters comes round within it, so only its place in the half (0.5) or quarter (0.25) counts. Any other length: the beat,
// which a loop off the grid loses at every pass. `beats` in the follower's.
double phasePeriod(double beats);

// What the follower's player gets: a new tempo (setSpeed) when it changes, a jump of the playhead by
// this many seconds of the track, and the phase nudge (setSyncNudge; 1: none).
struct Action
{
    std::optional<double> speed;
    std::optional<double> jumpSeconds;
    double nudge = 1.0;
};

// Why `self` cannot be synced to `other`: empty when it can (both need a beat grid).
juce::String whyNot(const Deck& self, const Deck& other);
} // namespace syncfollow

class SyncFollower
{
public:
    bool synced(int deck) const { return on[(size_t)deck]; }
    // SYNC on (when whyNot is empty for it: true) or off.
    bool engage(int deck, const syncfollow::Deck& self, const syncfollow::Deck& other);
    void release(int deck);
    // A new track on `deck`: its multiple is chosen again at the next step (the follower's own, or the
    // multiple of the deck following it).
    void trackChanged(int deck);

    // The deck `deck` follows: the other one; none while not synced, or while both are synced and the
    // other was synced first (the newer follows, the older holds: two decks never chase each other).
    std::optional<int> leaderOf(int deck) const { return leaderOf(deck, -1); }
    // With a master (MasterState; -1 none): a synced deck follows the master, the master follows nobody
    // (SYNC on it does nothing); without one, as above.
    std::optional<int> leaderOf(int deck, int master) const;

    // One step of a synced deck against its leader; nothing for a deck that is not synced.
    syncfollow::Action step(int deck, const syncfollow::Deck& self, const syncfollow::Deck& leader);
    double multiple(int deck) const { return multiples[(size_t)deck]; }

private:
    std::array<bool, syncfollow::decks> on{};
    std::array<double, syncfollow::decks> multiples{};
    std::array<long long, syncfollow::decks> since{};
    long long presses = 0;
};

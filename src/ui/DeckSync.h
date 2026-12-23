// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "DeckEngine.h"
#include "MasterState.h"
#include "PitchBend.h"
#include "SyncFollower.h"

#include <array>
#include <optional>

// SYNC between a DeckEngine's two decks, applied to their players (plan tunes-tempo-sync-master, step 2):
// the glue around SyncFollower, as StemDeck's updateSync is around followLeader, without its panels. Local
// only. Message thread: tick() runs on the window's sync timer; the positions are carried to `now` from
// the audio thread's stamps (positionAt), so the jitter of a block does not wobble the nudge.
class DeckSync
{
public:
    explicit DeckSync(DeckEngine&);

    // SYNC on (when both decks have a grid) or off; off, the deck keeps the tempo it plays and loses the
    // nudge. True when it is synced afterwards.
    bool pressSync(int deck);
    // On or off as asked, for one who does not press (the Auto-DJ); on only as pressSync allows it.
    void setSynced(int deck, bool on);
    bool synced(int deck) const { return follower.synced(deck); }
    // Why SYNC cannot be pressed on `deck` now; empty when it can.
    juce::String syncWhy(int deck) const;
    // The deck `deck` follows now; none while not synced or holding.
    std::optional<int> follows(int deck) const;

    // MASTER (step 3): which deck leads a synced one (-1: none); pressed, MasterState's rule.
    void pressMaster(int deck);
    int master() const;

    // A bend key's press and its release: the deck plays `percent` slower or faster while it is held, then its tempo as
    // before; the phase won stays. A deck that follows cannot bend, and one that becomes a follower ends its bend at
    // once: SYNC would work against it. The later release then does nothing.
    void bend(int deck, pitchbend::Direction, bool down, int percent = pitchbend::defaultPercent);
    // The window lost the keyboard: no release would come any more.
    void releaseBends();

    // A new track on `deck` (a load): SYNC stays on and follows on the new grid, or drops off without one.
    void trackLoaded(int deck);

    // One follow step for every synced deck; `nowSeconds` on juce::Time::getMillisecondCounterHiRes()'s
    // clock (the players' stamps).
    void tick(double nowSeconds);

    static double nowSeconds();

private:
    syncfollow::Deck stateOf(int deck, double nowSeconds) const;
    master::Playing playing() const;
    void releaseDeck(int deck);
    void endBend(int deck);
    void endFollowersBends();

    DeckEngine& engine;
    SyncFollower follower;
    MasterState masterState;
    std::array<pitchbend::Hold, DeckEngine::decks> bends;
};

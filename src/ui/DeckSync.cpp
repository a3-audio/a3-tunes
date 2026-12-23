// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "DeckSync.h"

#include <FollowLeader.h>

DeckSync::DeckSync(DeckEngine& decks) : engine(decks) {}

double DeckSync::nowSeconds()
{
    return juce::Time::getMillisecondCounterHiRes() / 1000.0;
}

// The deck as the follow step needs it, its position carried from the audio thread's stamp to `now`.
syncfollow::Deck DeckSync::stateOf(int deck, double now) const
{
    const auto& host = engine.deck(deck);
    const auto& player = host.player();
    syncfollow::Deck state;
    if (host.hasGrid())
        state.grid = player.getBeatGrid();
    state.speed = player.getSpeed();
    state.effectiveRate = player.getEffectiveRate();
    state.playing = player.isPlaying();
    state.scratching = player.isScratching();
    state.position = positionAt(player.getPosition(), player.getPositionStamp(), now, state.effectiveRate,
                                state.playing && !state.scratching);
    return state;
}

juce::String DeckSync::syncWhy(int deck) const
{
    const auto now = nowSeconds();
    return syncfollow::whyNot(stateOf(deck, now), stateOf(1 - deck, now));
}

std::optional<int> DeckSync::follows(int deck) const
{
    return follower.leaderOf(deck, masterState.master());
}

bool DeckSync::pressSync(int deck)
{
    if (follower.synced(deck))
    {
        releaseDeck(deck);
        return false;
    }
    const auto now = nowSeconds();
    return follower.engage(deck, stateOf(deck, now), stateOf(1 - deck, now));
}

void DeckSync::setSynced(int deck, bool on)
{
    if (on != synced(deck))
        pressSync(deck);
}

void DeckSync::releaseDeck(int deck)
{
    follower.release(deck);
    engine.deck(deck).player().setSyncNudge(1.0);
}

void DeckSync::trackLoaded(int deck)
{
    follower.trackChanged(deck);
    if (follower.synced(deck) && !engine.deck(deck).hasGrid())
        releaseDeck(deck);
}

void DeckSync::tick(double now)
{
    masterState.update(playing()); // a master that stops hands over; the only deck playing leads
    for (int d = 0; d < DeckEngine::decks; ++d)
    {
        if (!follower.synced(d))
            continue;
        const auto self = stateOf(d, now), other = stateOf(1 - d, now);
        if (syncfollow::whyNot(self, other).isNotEmpty())
        {
            releaseDeck(d); // a grid went (a new track without one): SYNC drops
            continue;
        }
        auto& player = engine.deck(d).player();
        if (!follows(d))
        {
            player.setSyncNudge(1.0); // it leads (holds) now
            continue;
        }
        const auto action = follower.step(d, self, other);
        if (action.speed)
            player.setSpeed(*action.speed);
        if (action.jumpSeconds)
            player.setPosition(player.getPosition() + *action.jumpSeconds);
        player.setSyncNudge(action.nudge);
    }
}

master::Playing DeckSync::playing() const
{
    return {engine.deck(0).player().isPlaying(), engine.deck(1).player().isPlaying()};
}

void DeckSync::pressMaster(int deck)
{
    masterState.press(deck, playing());
}

int DeckSync::master() const
{
    return masterState.master();
}

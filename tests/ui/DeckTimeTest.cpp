// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "ui/DeckTime.h"

#include <gtest/gtest.h>

namespace
{
using decktime::Warning;

// A deck of a 300 s track that plays at the grid's tempo with `left` seconds to go.
decktime::Deck playingWith(double left)
{
    decktime::Deck deck;
    deck.length = 300.0;
    deck.position = 300.0 - left;
    deck.playing = true;
    return deck;
}
} // namespace

TEST(DeckTime, RemainingIsRealTimeAtTheTempo)
{
    auto deck = playingWith(60.0);
    EXPECT_NEAR(decktime::remaining(deck), 60.0, 1e-9);
    deck.tempo = 1.08;
    EXPECT_NEAR(decktime::remaining(deck), 55.6, 0.05);
    deck.position = 301.0;
    EXPECT_EQ(decktime::remaining(deck), 0.0) << "never below zero";
    deck.position = 240.0;
    deck.tempo = 0.0;
    EXPECT_NEAR(decktime::remaining(deck), 60.0, 1e-9) << "no tempo yet: the track's own";
}

TEST(DeckTime, OrangeAt30BlinkAt10)
{
    const decktime::Limits limits;
    EXPECT_EQ(decktime::warningFor(playingWith(30.1), limits), Warning::none);
    EXPECT_EQ(decktime::warningFor(playingWith(30.0), limits), Warning::orange);
    EXPECT_EQ(decktime::warningFor(playingWith(10.1), limits), Warning::orange);
    EXPECT_EQ(decktime::warningFor(playingWith(10.0), limits), Warning::blink);
    EXPECT_EQ(decktime::warningFor(playingWith(0.0), limits), Warning::blink);
    auto faster = playingWith(33.0);
    faster.tempo = 1.16;
    EXPECT_EQ(decktime::warningFor(faster, limits), Warning::orange) << "28.4 s of real time";
}

TEST(DeckTime, InPauseOrangeButNoBlink)
{
    auto deck = playingWith(20.0);
    deck.playing = false;
    EXPECT_EQ(decktime::warningFor(deck, {}), Warning::orange);
    deck.position = 295.0;
    EXPECT_EQ(decktime::warningFor(deck, {}), Warning::orange);
}

TEST(DeckTime, ALoopHoldsTheWarning)
{
    auto deck = playingWith(5.0);
    deck.looping = true;
    EXPECT_EQ(decktime::warningFor(deck, {}), Warning::none);
}

TEST(DeckTime, ZeroTurnsAStageOff)
{
    EXPECT_EQ(decktime::warningFor(playingWith(20.0), {0, 10}), Warning::none);
    EXPECT_EQ(decktime::warningFor(playingWith(5.0), {0, 10}), Warning::blink);
    EXPECT_EQ(decktime::warningFor(playingWith(5.0), {30, 0}), Warning::orange);
    EXPECT_EQ(decktime::warningFor(playingWith(0.0), {0, 0}), Warning::none);
}

TEST(DeckTime, ATrackShorterThanTheTimeWarnsFromItsStart)
{
    decktime::Deck deck;
    deck.length = 20.0;
    deck.playing = true;
    EXPECT_EQ(decktime::warningFor(deck, {}), Warning::orange);
}

TEST(DeckTime, AnEmptyDeckDoesNotWarn)
{
    EXPECT_EQ(decktime::warningFor({}, {}), Warning::none);
}

TEST(DeckTime, TheModesWords)
{
    for (const auto mode : {decktime::Mode::remain, decktime::Mode::elapsed})
    {
        EXPECT_EQ(decktime::modeOf(decktime::word(mode)), mode);
        EXPECT_NE(decktime::other(mode), mode);
    }
    EXPECT_FALSE(decktime::modeOf("sideways").has_value());
}

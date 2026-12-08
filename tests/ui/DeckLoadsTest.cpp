// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "ui/DeckLoads.h"

#include <gtest/gtest.h>

namespace
{
const juce::File glow("/lib/Cirez D - Glow.a3mkv");
const juce::File nights("/lib/Felix Reichelt - 1001 Nights.a3mkv");
} // namespace

TEST(DeckLoads, NothingIsLoadedAtFirst)
{
    const DeckLoads loads;
    EXPECT_FALSE(loads.isLoaded(glow));
    EXPECT_EQ(loads.badge(glow), "");
    EXPECT_EQ(loads.fileOn(0), juce::File());
    EXPECT_FALSE(loads.isLoaded(juce::File())) << "an empty deck is not a loaded empty file";
}

TEST(DeckLoads, EachDeckBadgesItsOwnTrack)
{
    DeckLoads loads;
    loads.set(0, glow);
    loads.set(1, nights);
    EXPECT_EQ(loads.badge(glow), "A");
    EXPECT_EQ(loads.badge(nights), "B");
    EXPECT_TRUE(loads.isOn(0, glow));
    EXPECT_FALSE(loads.isOn(1, glow));
    EXPECT_TRUE(loads.isOn(1, nights));
    EXPECT_EQ(loads.fileOn(1), nights);
}

TEST(DeckLoads, TheSameTrackOnBothDecksIsBadgedAB)
{
    DeckLoads loads;
    loads.set(0, glow);
    loads.set(1, glow);
    EXPECT_EQ(loads.badge(glow), "AB");
    EXPECT_FALSE(loads.isLoaded(nights));
}

TEST(DeckLoads, ALoadReplacesTheDecksTrackAndAnEmptyFileClearsIt)
{
    DeckLoads loads;
    loads.set(0, glow);
    loads.set(0, nights);
    EXPECT_FALSE(loads.isLoaded(glow)) << "the deck holds one track";
    EXPECT_EQ(loads.badge(nights), "A");
    loads.set(0, juce::File());
    EXPECT_FALSE(loads.isLoaded(nights));
}

TEST(DeckLoads, ADeckOutsideTheTwoIsIgnoredAndEqualityComparesTheFiles)
{
    DeckLoads loads;
    loads.set(2, glow);
    loads.set(-1, glow);
    EXPECT_FALSE(loads.isLoaded(glow));
    EXPECT_FALSE(loads.isOn(5, glow));
    EXPECT_EQ(loads, DeckLoads{});
    loads.set(1, glow);
    EXPECT_NE(loads, DeckLoads{});
}

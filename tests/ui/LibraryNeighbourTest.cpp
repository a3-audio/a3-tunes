// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
// The EDIT page's < and > keys: the track before and after a deck's in the whole library's order.
#include "ui/LibraryNeighbour.h"

#include <gtest/gtest.h>

namespace
{
const std::vector<juce::File> library{juce::File("/m/a.a3t"), juce::File("/m/b.a3t"), juce::File("/m/c.a3t")};
}

TEST(LibraryNeighbour, AMiddleTrackHasBoth)
{
    const auto n = libraryneighbour::around(library, library[1]);
    ASSERT_TRUE(n.previous.has_value());
    ASSERT_TRUE(n.next.has_value());
    EXPECT_EQ(*n.previous, library[0]);
    EXPECT_EQ(*n.next, library[2]);
}

TEST(LibraryNeighbour, TheEndsHaveNoNeighbourBeyondThem)
{
    EXPECT_FALSE(libraryneighbour::around(library, library[0]).previous.has_value());
    EXPECT_TRUE(libraryneighbour::around(library, library[0]).next.has_value());
    EXPECT_FALSE(libraryneighbour::around(library, library[2]).next.has_value());
    EXPECT_TRUE(libraryneighbour::around(library, library[2]).previous.has_value());
}

TEST(LibraryNeighbour, AnEmptyDeckGetsTheFirstForNextAndTheLastForPrevious)
{
    const auto n = libraryneighbour::around(library, juce::File());
    ASSERT_TRUE(n.previous.has_value());
    ASSERT_TRUE(n.next.has_value());
    EXPECT_EQ(*n.next, library.front());
    EXPECT_EQ(*n.previous, library.back());
}

TEST(LibraryNeighbour, ATrackOutsideTheLibraryIsTreatedLikeAnEmptyDeck)
{
    const auto n = libraryneighbour::around(library, juce::File("/elsewhere/x.a3t"));
    EXPECT_EQ(*n.next, library.front());
    EXPECT_EQ(*n.previous, library.back());
}

TEST(LibraryNeighbour, AnEmptyLibraryHasNone)
{
    const auto n = libraryneighbour::around({}, library[0]);
    EXPECT_FALSE(n.previous.has_value());
    EXPECT_FALSE(n.next.has_value());
}

TEST(LibraryNeighbour, ALibraryOfOneHasNoneForItsOwnTrack)
{
    const auto n = libraryneighbour::around({library[0]}, library[0]);
    EXPECT_FALSE(n.previous.has_value());
    EXPECT_FALSE(n.next.has_value());
}

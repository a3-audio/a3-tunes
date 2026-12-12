// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
// The SHIFT tile under a deck's filter: one key, the latch's lit state.
#include "ui/ShiftTile.h"
#include "MessagePump.h"

#include <gtest/gtest.h>

TEST(ShiftTile, TheKeyIsTheOneKeySizeInTheMiddleOfItsTile)
{
    ShiftTile tile;
    tile.setSize(92, 50);
    tile.setKeySize(68, 38);
    const auto key = tile.key().getBounds();
    EXPECT_EQ(key.getWidth(), 68);
    EXPECT_EQ(key.getHeight(), 38);
    EXPECT_EQ(key.getCentre(), tile.getLocalBounds().getCentre());
    EXPECT_EQ(tile.key().getButtonText(), "SHIFT");
}

TEST(ShiftTile, ATapArmsTheLatchAndTheKeyShowsIt)
{
    ShiftTile tile;
    tile.setSize(92, 50);
    tile.setKeySize(68, 38);
    tile.key().triggerClick(); // a click is posted: the message loop delivers it
    uitest::pumpFor(20);
    EXPECT_TRUE(tile.state().latched());
    EXPECT_TRUE(tile.key().getToggleState()) << "lit while armed";
    EXPECT_TRUE(tile.state().take(false));
    EXPECT_FALSE(tile.key().getToggleState()) << "the press used it up: unlit";
    tile.key().triggerClick();
    tile.key().triggerClick();
    uitest::pumpFor(20);
    EXPECT_FALSE(tile.state().latched()) << "a second tap clears it";
    EXPECT_FALSE(tile.key().getToggleState());
}

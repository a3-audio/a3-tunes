// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "ui/MasterState.h"

#include <gtest/gtest.h>

// The rule's own table moved to a3-deck with chooseMaster (tests/MasterChoice.cpp, TheWholeRule).

// The state across ticks: a deck that plays alone becomes master; pressing MASTER on it turns it off and
// it stays off while it plays alone; pressed again it is back; the other deck's press takes it over; a
// master that stops while the other plays hands over.
TEST(MasterState, PressAndTheTicksTogether)
{
    MasterState state;
    EXPECT_EQ(state.master(), -1);
    state.update({true, false});
    EXPECT_EQ(state.master(), 0) << "the lone deck";
    state.press(0, {true, false});
    EXPECT_EQ(state.master(), -1) << "turned off";
    state.update({true, false});
    EXPECT_EQ(state.master(), -1) << "and stays off, not straight back by the lone-deck rule";
    state.press(1, {true, false});
    EXPECT_EQ(state.master(), 1) << "pressed: B, standing";
    EXPECT_TRUE(state.isMaster(1));
    state.update({true, false});
    EXPECT_EQ(state.master(), 0) << "B stands while A plays: A takes over";
    state.update({false, true});
    EXPECT_EQ(state.master(), 1) << "A stops, B plays: B";
}

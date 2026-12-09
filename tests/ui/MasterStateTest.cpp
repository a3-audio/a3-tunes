// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "ui/MasterState.h"

#include <gtest/gtest.h>

// The rule, as a3-stemdeck's chooseMaster has it (its own test's table).
TEST(MasterState, TheRuleIsStemDecksChooseMaster)
{
    struct Row
    {
        int pressed;
        master::Playing playing;
        int current;
        bool automatic;
        int chosen;
        const char* why;
    };
    const Row rows[] = {
        {0, {false, false}, -1, true, 0, "pressed wins"},
        {1, {true, false}, 0, true, 1, "pressed hands over"},
        {0, {true, true}, 0, true, -1, "pressed on the master: off"},
        {-1, {false, true}, 0, true, 1, "the master stops, the other plays: handover"},
        {-1, {false, false}, 0, true, 0, "neither plays: the master stays"},
        {-1, {true, true}, 1, true, 1, "both play: the master stays"},
        {-1, {true, false}, -1, true, 0, "none: the only one playing"},
        {-1, {false, true}, -1, true, 1, "none: the only one playing (B)"},
        {-1, {true, true}, -1, true, -1, "two playing, none chosen: none"},
        {-1, {false, false}, -1, true, -1, "nobody plays: none"},
        {-1, {true, false}, -1, false, -1, "not automatic: none"},
    };
    for (const auto& row : rows)
        EXPECT_EQ(master::choose(row.pressed, row.playing, row.current, row.automatic), row.chosen) << row.why;
}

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

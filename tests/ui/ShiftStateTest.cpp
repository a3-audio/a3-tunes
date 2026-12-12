// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
// SHIFT on a touch screen: a latch, one press long.
#include "ui/ShiftState.h"

#include <gtest/gtest.h>

TEST(ShiftState, ATapArmsItAndTheNextPressTakesIt)
{
    ShiftState shift;
    EXPECT_FALSE(shift.latched());
    EXPECT_FALSE(shift.take(false)) << "unarmed: a plain press";
    shift.toggle();
    EXPECT_TRUE(shift.latched());
    EXPECT_TRUE(shift.take(false)) << "the press after the tap is a SHIFT press";
    EXPECT_FALSE(shift.latched()) << "and lets go";
    EXPECT_FALSE(shift.take(false));
}

TEST(ShiftState, ASecondTapClearsIt)
{
    ShiftState shift;
    shift.toggle();
    shift.toggle();
    EXPECT_FALSE(shift.latched());
    EXPECT_FALSE(shift.take(false));
}

TEST(ShiftState, TheKeyboardsShiftCountsAndLeavesTheLatchAlone)
{
    ShiftState shift;
    EXPECT_TRUE(shift.take(true)) << "Shift held on the keyboard";
    EXPECT_FALSE(shift.latched());
    shift.toggle();
    EXPECT_TRUE(shift.take(true));
    EXPECT_FALSE(shift.latched()) << "one press uses the latch up either way";
}

TEST(ShiftState, ItReportsEachChangeOfTheLatch)
{
    ShiftState shift;
    std::vector<bool> seen;
    shift.onChange = [&](bool latched) { seen.push_back(latched); };
    shift.take(false); // nothing armed: no change
    shift.toggle();
    shift.take(false);
    shift.toggle();
    shift.toggle();
    EXPECT_EQ(seen, (std::vector<bool>{true, false, true, false}));
}

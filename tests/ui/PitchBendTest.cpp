// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "ui/PitchBend.h"

#include <gtest/gtest.h>

using pitchbend::Direction;

TEST(PitchBend, TheLastKeyPressedCountsThenTheOneStillHeld)
{
    pitchbend::Hold hold;
    EXPECT_FALSE(hold.held());
    EXPECT_EQ(hold.factor(4), 1.0);
    hold.press(Direction::slower);
    EXPECT_DOUBLE_EQ(hold.factor(4), 0.96);
    hold.press(Direction::faster);
    EXPECT_DOUBLE_EQ(hold.factor(4), 1.04) << "both held";
    hold.release(Direction::faster);
    EXPECT_DOUBLE_EQ(hold.factor(4), 0.96) << "the other is still down";
    hold.release(Direction::slower);
    EXPECT_EQ(hold.factor(4), 1.0);

    hold.press(Direction::slower);
    hold.press(Direction::faster);
    hold.release(Direction::slower);
    EXPECT_DOUBLE_EQ(hold.factor(4), 1.04) << "the earlier one let go of";
    hold.release(Direction::faster);
    EXPECT_FALSE(hold.held());
}

// Every touch arrives twice, and the keyboard repeats.
TEST(PitchBend, ASecondPressAndAReleaseWithoutOneChangeNothing)
{
    pitchbend::Hold hold;
    hold.release(Direction::faster);
    EXPECT_FALSE(hold.held());
    hold.press(Direction::faster);
    hold.press(Direction::faster);
    hold.release(Direction::faster);
    EXPECT_FALSE(hold.held()) << "one release ends it";
    hold.press(Direction::faster);
    hold.press(Direction::slower);
    hold.clear();
    hold.release(Direction::slower);
    EXPECT_FALSE(hold.held());
}

TEST(PitchBend, TheSizesAreTwoFourAndEight)
{
    for (const auto percent : {2, 4, 8})
        EXPECT_TRUE(pitchbend::isSize(percent)) << percent;
    for (const auto percent : {-4, 0, 3, 100})
        EXPECT_FALSE(pitchbend::isSize(percent)) << percent;
    EXPECT_EQ(pitchbend::defaultPercent, 4);
}

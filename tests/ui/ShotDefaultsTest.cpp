// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
// The settings the next new shot gets (decided 2026-12-12): the settings box edits them while no shot is selected.
#include "ui/ShotDefaults.h"

#include <gtest/gtest.h>

TEST(ShotDefaults, StartAsTheDecksShot)
{
    ShotDefaults defaults;
    EXPECT_EQ(defaults.shape, a3t::Shape::orbit);
    EXPECT_DOUBLE_EQ(defaults.bars, 4.0);
    EXPECT_EQ(defaults.speed, a3t::NoteValue::oneBar) << "an ORBIT laps once a bar";
    EXPECT_FALSE(defaults.reversed);
}

TEST(ShotDefaults, ANewShotTakesThem)
{
    ShotDefaults defaults;
    defaults.shape = a3t::Shape::rise;
    defaults.bars = 8.0;
    defaults.reversed = true;
    defaults.speed = a3t::NoteValue::eighth;
    a3t::Event shot;
    shot.type = a3t::EventType::shot;
    shot.beat = 12.0;
    shot.stem = 2;
    const auto made = defaults.appliedTo(shot);
    EXPECT_EQ(made.shape, a3t::Shape::rise);
    EXPECT_DOUBLE_EQ(made.bars, 8.0);
    EXPECT_TRUE(made.reversed);
    EXPECT_EQ(made.speed, a3t::NoteValue::eighth);
    EXPECT_DOUBLE_EQ(made.beat, 12.0) << "where and on which stem stay the caller's";
    EXPECT_EQ(made.stem, 2);
}

TEST(ShotDefaults, TheHeightModulationStartsOffAndANewShotTakesIt)
{
    ShotDefaults defaults;
    EXPECT_FALSE(defaults.elevBase.has_value());
    EXPECT_FALSE(defaults.elevDepth.has_value());
    EXPECT_FALSE(defaults.elevRate.has_value()) << "one wave across the shot";
    EXPECT_FALSE(defaults.elevInvert);
    defaults.elevBase = 30.0;
    defaults.elevDepth = 25.0;
    defaults.elevRate = a3t::NoteValue::twoBars;
    defaults.elevInvert = true;
    const auto made = defaults.appliedTo({});
    EXPECT_EQ(made.elevBase, std::optional<double>(30.0));
    EXPECT_EQ(made.elevDepth, std::optional<double>(25.0));
    EXPECT_EQ(made.elevRate, a3t::NoteValue::twoBars);
    EXPECT_TRUE(made.elevInvert);
}

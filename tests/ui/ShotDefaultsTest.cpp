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
    EXPECT_DOUBLE_EQ(defaults.speed, 1.0);
    EXPECT_FALSE(defaults.reversed);
}

TEST(ShotDefaults, TheKeysStepAsTheDecksDo)
{
    ShotDefaults defaults;
    defaults.press(stemevents::ShotKey::longer);
    EXPECT_DOUBLE_EQ(defaults.bars, 8.0);
    defaults.press(stemevents::ShotKey::shorter);
    defaults.press(stemevents::ShotKey::shorter);
    EXPECT_DOUBLE_EQ(defaults.bars, 2.0);
    defaults.press(stemevents::ShotKey::faster);
    EXPECT_DOUBLE_EQ(defaults.speed, 2.0);
    defaults.press(stemevents::ShotKey::slower);
    defaults.press(stemevents::ShotKey::slower);
    EXPECT_DOUBLE_EQ(defaults.speed, 0.5);
    defaults.press(stemevents::ShotKey::reverse);
    EXPECT_TRUE(defaults.reversed);
    defaults.press(stemevents::ShotKey::forward);
    EXPECT_FALSE(defaults.reversed);
}

TEST(ShotDefaults, ANewShotTakesThem)
{
    ShotDefaults defaults;
    defaults.shape = a3t::Shape::rise;
    defaults.press(stemevents::ShotKey::longer);
    defaults.press(stemevents::ShotKey::reverse);
    defaults.press(stemevents::ShotKey::faster);
    a3t::Event shot;
    shot.type = a3t::EventType::shot;
    shot.beat = 12.0;
    shot.stem = 2;
    const auto made = defaults.appliedTo(shot);
    EXPECT_EQ(made.shape, a3t::Shape::rise);
    EXPECT_DOUBLE_EQ(made.bars, 8.0);
    EXPECT_TRUE(made.reversed);
    EXPECT_DOUBLE_EQ(made.speed, 2.0);
    EXPECT_DOUBLE_EQ(made.beat, 12.0) << "where and on which stem stay the caller's";
    EXPECT_EQ(made.stem, 2);
}

TEST(ShotDefaults, TheHeightModulationStartsOffAndANewShotTakesIt)
{
    ShotDefaults defaults;
    EXPECT_FALSE(defaults.elevBase.has_value());
    EXPECT_FALSE(defaults.elevDepth.has_value());
    EXPECT_DOUBLE_EQ(defaults.elevRate, 1.0);
    EXPECT_FALSE(defaults.elevInvert);
    defaults.elevBase = 30.0;
    defaults.elevDepth = 25.0;
    defaults.elevRate = 2.0;
    defaults.elevInvert = true;
    const auto made = defaults.appliedTo({});
    EXPECT_EQ(made.elevBase, std::optional<double>(30.0));
    EXPECT_EQ(made.elevDepth, std::optional<double>(25.0));
    EXPECT_DOUBLE_EQ(made.elevRate, 2.0);
    EXPECT_TRUE(made.elevInvert);
}

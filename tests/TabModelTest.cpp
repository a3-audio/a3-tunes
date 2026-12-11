// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
// The tab model of the window (mockup play-mirrored, 2026-12-09): pure, so it runs in the CLI's runner.
#include "ui/TabModel.h"

#include <gtest/gtest.h>

#include <string>

using tabs::Effect;
using tabs::Sub;
using tabs::Tab;
using tabs::TabModel;

// PLAY and EDIT only: the library's keys moved into its own strip under the decks, MENU became the gear key.
TEST(TabModel, NamesArePlayAndEditWithEditsSubTabs)
{
    ASSERT_EQ(tabs::tabCount, 2);
    EXPECT_EQ(std::string(TabModel::name(Tab::play)), "PLAY");
    EXPECT_EQ(std::string(TabModel::name(Tab::edit)), "EDIT");
    ASSERT_EQ(tabs::subCount, 3);
    EXPECT_EQ(std::string(TabModel::name(Sub::stem)), "STEM");
    EXPECT_EQ(std::string(TabModel::name(Sub::threeD)), "3D");
    EXPECT_EQ(std::string(TabModel::name(Sub::grid)), "GRID");
}

TEST(TabModel, OnlyTheSubPagesThatExistAreEnabled)
{
    EXPECT_TRUE(TabModel::enabled(Sub::threeD));
    EXPECT_FALSE(TabModel::enabled(Sub::stem));
    EXPECT_FALSE(TabModel::enabled(Sub::grid));
}

// The library is PLAY's lower part: the window starts on PLAY.
TEST(TabModel, StartsOnPlay)
{
    const TabModel model;
    EXPECT_EQ(model.active(), Tab::play);
    EXPECT_EQ(model.activeSub(), Sub::threeD);
    EXPECT_FALSE(model.subTabsShown());
}

TEST(TabModel, PlayAndEditAreTwoPages)
{
    TabModel model;
    EXPECT_EQ(model.select(Tab::edit), Effect::showPage);
    EXPECT_EQ(model.active(), Tab::edit);
    EXPECT_EQ(model.select(Tab::play), Effect::showPage);
    EXPECT_EQ(model.active(), Tab::play);
}

TEST(TabModel, TheSameTabTwiceDoesNothing)
{
    TabModel model;
    EXPECT_EQ(model.select(Tab::play), Effect::nothing) << "a key pressed twice is one change";
    model.select(Tab::edit);
    EXPECT_EQ(model.select(Tab::edit), Effect::nothing);
}

TEST(TabModel, ADisabledSubTabDoesNothing)
{
    TabModel model;
    model.select(Tab::edit);
    EXPECT_EQ(model.select(Sub::stem), Effect::nothing);
    EXPECT_EQ(model.select(Sub::grid), Effect::nothing);
    EXPECT_EQ(model.activeSub(), Sub::threeD);
}

TEST(TabModel, ASubTabSelectsEdit)
{
    TabModel model;
    EXPECT_EQ(model.select(Sub::threeD), Effect::showPage) << "from PLAY";
    EXPECT_EQ(model.active(), Tab::edit);
    EXPECT_EQ(model.select(Sub::threeD), Effect::nothing);
}

// The sub-tabs are EDIT's: shown on its page only, the active one lit there.
TEST(TabModel, TheSubTabsBelongToEdit)
{
    TabModel model;
    EXPECT_TRUE(model.lit(Tab::play));
    EXPECT_FALSE(model.lit(Tab::edit));
    EXPECT_FALSE(model.subTabsShown());
    EXPECT_FALSE(model.lit(Sub::threeD));

    model.select(Tab::edit);
    EXPECT_TRUE(model.lit(Tab::edit));
    EXPECT_TRUE(model.subTabsShown());
    EXPECT_TRUE(model.lit(Sub::threeD));
    EXPECT_FALSE(model.lit(Sub::grid));
}

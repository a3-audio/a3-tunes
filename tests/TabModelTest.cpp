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

// LIVE (the old PLAY page) and the editor's 3D · GRID · CUE · STEM; the page behind them is still Tab::edit.
TEST(TabModel, NamesAreLiveAndTheEditorsSubTabs)
{
    ASSERT_EQ(tabs::tabCount, 2);
    EXPECT_EQ(std::string(TabModel::name(Tab::play)), "LIVE");
    EXPECT_EQ(std::string(TabModel::name(Tab::edit)), "EDIT");
    ASSERT_EQ(tabs::subCount, 5);
    EXPECT_EQ(std::string(TabModel::name(Sub::stem)), "STEM");
    std::string order;
    for (int i = 0; i < tabs::subCount; ++i)
        order += std::string(i ? " " : "") + TabModel::name(tabs::subAt(i));
    EXPECT_EQ(order, "3D GRID CUE STEM TAGS") << "STEM right of CUE, TAGS (the track's tags, 2026-12-17) right of STEM";
    EXPECT_EQ(std::string(TabModel::name(Sub::tags)), "TAGS");
    EXPECT_EQ(std::string(TabModel::name(Sub::threeD)), "3D");
    EXPECT_EQ(std::string(TabModel::name(Sub::grid)), "GRID");
    EXPECT_EQ(std::string(TabModel::name(Sub::cue)), "CUE");
}

TEST(TabModel, OnlyTheSubPagesThatExistAreEnabled)
{
    EXPECT_TRUE(TabModel::enabled(Sub::threeD));
    EXPECT_TRUE(TabModel::enabled(Sub::stem));
    EXPECT_TRUE(TabModel::enabled(Sub::tags));
    EXPECT_TRUE(TabModel::enabled(Sub::grid));
    EXPECT_TRUE(TabModel::enabled(Sub::cue)) << "the CUE page (loops slice 6)";
}

// The library is PLAY's lower part: the window starts on PLAY.
TEST(TabModel, StartsOnPlay)
{
    const TabModel model;
    EXPECT_EQ(model.active(), Tab::play);
    EXPECT_EQ(model.activeSub(), Sub::threeD);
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

TEST(TabModel, CueIsASubPageOfTheEditor)
{
    TabModel model;
    model.select(Tab::edit);
    EXPECT_EQ(model.select(Sub::cue), Effect::mark);
    EXPECT_EQ(model.activeSub(), Sub::cue);
    EXPECT_EQ(model.select(Sub::cue), Effect::nothing) << "the lit key again";
}

TEST(TabModel, StemAndGridAreSubPagesOfTheEditor)
{
    TabModel model;
    EXPECT_EQ(model.select(Sub::stem), Effect::showPage) << "from LIVE";
    EXPECT_EQ(model.activeSub(), Sub::stem);
    EXPECT_EQ(model.select(Sub::grid), Effect::mark) << "on the editor, only the lit sub-tab moves";
    EXPECT_EQ(model.activeSub(), Sub::grid);
    EXPECT_TRUE(model.lit(Sub::grid));
    EXPECT_FALSE(model.lit(Sub::stem));
}

TEST(TabModel, ASubTabSelectsEdit)
{
    TabModel model;
    EXPECT_EQ(model.select(Sub::threeD), Effect::showPage) << "from PLAY";
    EXPECT_EQ(model.active(), Tab::edit);
    EXPECT_EQ(model.select(Sub::threeD), Effect::nothing);
}

// The sub-tabs are always on the bar; the active one is lit on the editor's page only.
TEST(TabModel, TheSubTabsAreLitOnTheEditPageOnly)
{
    TabModel model;
    EXPECT_TRUE(model.lit(Tab::play));
    EXPECT_FALSE(model.lit(Tab::edit));
    EXPECT_FALSE(model.lit(Sub::threeD));

    model.select(Tab::edit);
    EXPECT_TRUE(model.lit(Tab::edit));
    EXPECT_TRUE(model.lit(Sub::threeD));
    EXPECT_FALSE(model.lit(Sub::grid));
}

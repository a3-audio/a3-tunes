// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
// The tab model of the window (CDJ page plan, Phase 1): pure, so it runs in the CLI's runner.
#include "ui/TabModel.h"

#include <gtest/gtest.h>

#include <string>

using tabs::Effect;
using tabs::Page;
using tabs::Sub;
using tabs::Tab;
using tabs::TabModel;

TEST(TabModel, NamesAreTheDecksKeysInOrder)
{
    const char* expected[] = {"SOURCE", "BROWSE", "TAGS", "PLAYLIST", "SEARCH", "MENU", "PLAY", "EDIT"};
    ASSERT_EQ(tabs::tabCount, 8);
    for (int i = 0; i < tabs::tabCount; ++i)
        EXPECT_EQ(std::string(TabModel::name(tabs::tabAt(i))), expected[i]);
    ASSERT_EQ(tabs::subCount, 3);
    EXPECT_EQ(std::string(TabModel::name(Sub::stem)), "STEM");
    EXPECT_EQ(std::string(TabModel::name(Sub::threeD)), "3D");
    EXPECT_EQ(std::string(TabModel::name(Sub::grid)), "GRID");
}

TEST(TabModel, OnlyThePagesThatExistAreEnabled)
{
    for (auto tab : {Tab::source, Tab::browse, Tab::menu, Tab::play, Tab::edit})
        EXPECT_TRUE(TabModel::enabled(tab)) << TabModel::name(tab);
    for (auto tab : {Tab::tags, Tab::playlist, Tab::search})
        EXPECT_FALSE(TabModel::enabled(tab)) << TabModel::name(tab) << ": no page yet";
    EXPECT_TRUE(TabModel::enabled(Sub::threeD));
    EXPECT_FALSE(TabModel::enabled(Sub::stem));
    EXPECT_FALSE(TabModel::enabled(Sub::grid));
}

TEST(TabModel, StartsOnBrowseShowingTheLibrary)
{
    const TabModel model;
    EXPECT_EQ(model.active(), Tab::browse);
    EXPECT_EQ(model.page(), Page::library);
    EXPECT_EQ(model.activeSub(), Sub::threeD);
}

TEST(TabModel, ATabOfAnotherPageShowsThatPage)
{
    TabModel model;
    EXPECT_EQ(model.select(Tab::edit), Effect::showPage);
    EXPECT_EQ(model.active(), Tab::edit);
    EXPECT_EQ(model.page(), Page::playEdit);
    EXPECT_EQ(model.select(Tab::browse), Effect::showPage);
    EXPECT_EQ(model.page(), Page::library);
}

TEST(TabModel, TheSameTabTwiceDoesNothing)
{
    TabModel model;
    EXPECT_EQ(model.select(Tab::browse), Effect::nothing);
    model.select(Tab::play);
    EXPECT_EQ(model.select(Tab::play), Effect::nothing) << "a key pressed twice is one change";
    EXPECT_EQ(model.active(), Tab::play);
}

TEST(TabModel, ATabOfTheShownPageOnlyMovesTheMark)
{
    TabModel model;
    EXPECT_EQ(model.select(Tab::source), Effect::mark) << "SOURCE and BROWSE are columns of one page";
    EXPECT_EQ(model.active(), Tab::source);
    EXPECT_EQ(model.page(), Page::library);

    model.select(Tab::play);
    EXPECT_EQ(model.select(Tab::edit), Effect::mark) << "PLAY and EDIT > 3D are one page on a big screen";
    EXPECT_EQ(model.page(), Page::playEdit);
}

TEST(TabModel, ADisabledTabDoesNothing)
{
    TabModel model;
    for (auto tab : {Tab::tags, Tab::playlist, Tab::search})
    {
        EXPECT_EQ(model.select(tab), Effect::nothing) << TabModel::name(tab);
        EXPECT_EQ(model.active(), Tab::browse);
    }
    model.select(Tab::edit);
    EXPECT_EQ(model.select(Sub::stem), Effect::nothing);
    EXPECT_EQ(model.select(Sub::grid), Effect::nothing);
    EXPECT_EQ(model.activeSub(), Sub::threeD);
}

TEST(TabModel, MenuOpensTheSettingsAndLeavesThePage)
{
    TabModel model;
    model.select(Tab::edit);
    EXPECT_EQ(model.select(Tab::menu), Effect::openMenu);
    EXPECT_EQ(model.active(), Tab::edit) << "the settings are a window: the page under it stays";
    EXPECT_EQ(model.page(), Page::playEdit);
    EXPECT_EQ(model.select(Tab::menu), Effect::openMenu) << "asked again, the window comes to the front";
}

TEST(TabModel, ASubTabSelectsEdit)
{
    TabModel model;
    EXPECT_EQ(model.select(Sub::threeD), Effect::showPage) << "from the library";
    EXPECT_EQ(model.active(), Tab::edit);
    EXPECT_EQ(model.select(Sub::threeD), Effect::nothing);
    model.select(Tab::play);
    EXPECT_EQ(model.select(Sub::threeD), Effect::mark);
    EXPECT_EQ(model.active(), Tab::edit);
}

TEST(TabModel, LitAndInView)
{
    TabModel model;
    EXPECT_TRUE(model.lit(Tab::browse));
    EXPECT_FALSE(model.lit(Tab::source));
    EXPECT_TRUE(model.inView(Tab::source)) << "the other column of the shown page";
    EXPECT_FALSE(model.inView(Tab::browse)) << "the lit key is not also 'in view'";
    EXPECT_FALSE(model.inView(Tab::tags)) << "a page that does not exist is never in view";
    EXPECT_FALSE(model.inView(Tab::play));
    EXPECT_FALSE(model.subTabsShown());

    model.select(Tab::edit);
    EXPECT_TRUE(model.lit(Tab::edit));
    EXPECT_TRUE(model.inView(Tab::play));
    EXPECT_FALSE(model.inView(Tab::menu));
    EXPECT_TRUE(model.subTabsShown());
    EXPECT_TRUE(model.lit(Sub::threeD));
    EXPECT_FALSE(model.lit(Sub::grid));

    model.select(Tab::play);
    EXPECT_TRUE(model.subTabsShown()) << "PLAY shows the editor too";
    EXPECT_FALSE(model.lit(Sub::threeD)) << "only under EDIT is a sub-tab the lit key";
}

// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "ui/GuiOptions.h"

#include <gtest/gtest.h>

TEST(GuiOptions, NoArgumentsGiveTheDefaults)
{
    juce::String error;
    const auto o = parseGuiOptions({}, error);
    ASSERT_TRUE(o.has_value()) << error;
    EXPECT_FALSE(o->smoke);
    EXPECT_EQ(o->library, juce::File());
}

TEST(GuiOptions, LibraryAndSmokeAreParsed)
{
    juce::String error;
    const auto o = parseGuiOptions(juce::StringArray{"--smoke", "--library", "/tmp/lib"}, error);
    ASSERT_TRUE(o.has_value()) << error;
    EXPECT_TRUE(o->smoke);
    EXPECT_EQ(o->library.getFullPathName(), "/tmp/lib");
}

TEST(GuiOptions, LibraryNeedsAValue)
{
    juce::String error;
    EXPECT_FALSE(parseGuiOptions(juce::StringArray{"--library"}, error).has_value());
    EXPECT_TRUE(error.contains("--library"));
}

TEST(GuiOptions, UnknownOptionIsNamed)
{
    juce::String error;
    EXPECT_FALSE(parseGuiOptions(juce::StringArray{"--bogus"}, error).has_value());
    EXPECT_TRUE(error.contains("--bogus"));
}

TEST(GuiOptions, OpenAndScreenshotAreParsed)
{
    juce::String error;
    const auto o = parseGuiOptions(juce::StringArray{"--open", "/tmp/a.a3mkv", "--screenshot", "/tmp/out.png"}, error);
    ASSERT_TRUE(o.has_value()) << error;
    EXPECT_EQ(o->open.getFullPathName(), "/tmp/a.a3mkv");
    EXPECT_EQ(o->screenshot.getFullPathName(), "/tmp/out.png");
}

TEST(GuiOptions, OpenAndScreenshotNeedValues)
{
    juce::String error;
    EXPECT_FALSE(parseGuiOptions(juce::StringArray{"--open"}, error).has_value());
    EXPECT_TRUE(error.contains("--open"));
    EXPECT_FALSE(parseGuiOptions(juce::StringArray{"--screenshot"}, error).has_value());
    EXPECT_TRUE(error.contains("--screenshot"));
}

TEST(GuiOptions, IndexOverridesTheDefaultIndexFile)
{
    juce::String error;
    const auto none = parseGuiOptions({}, error);
    ASSERT_TRUE(none.has_value()) << error;
    EXPECT_EQ(none->index, juce::File()) << "empty: the default place";
    const auto o = parseGuiOptions(juce::StringArray{"--index", "/tmp/i/library.json"}, error);
    ASSERT_TRUE(o.has_value()) << error;
    EXPECT_EQ(o->index.getFullPathName(), "/tmp/i/library.json");
    EXPECT_FALSE(parseGuiOptions(juce::StringArray{"--index"}, error).has_value());
    EXPECT_TRUE(error.contains("--index"));
}

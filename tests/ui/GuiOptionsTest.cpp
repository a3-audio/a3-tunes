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

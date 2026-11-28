// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "Options.h"

#include <gtest/gtest.h>

namespace
{
juce::StringArray args(std::initializer_list<const char*> items)
{
    juce::StringArray a;
    for (auto* s : items)
        a.add(s);
    return a;
}
}

TEST(ParsePrepare, InputIsRequired)
{
    juce::String error;
    EXPECT_FALSE(parsePrepare(args({"--out", "/tmp/o"}), error).has_value());
    EXPECT_TRUE(error.containsIgnoreCase("input"));
}

TEST(ParsePrepare, OutIsRequired)
{
    juce::String error;
    EXPECT_FALSE(parsePrepare(args({"/tmp/a.flac"}), error).has_value());
    EXPECT_TRUE(error.contains("--out"));
}

TEST(ParsePrepare, UnknownOptionIsNamed)
{
    juce::String error;
    EXPECT_FALSE(parsePrepare(args({"/tmp/a.flac", "--out", "/tmp/o", "--bogus"}), error).has_value());
    EXPECT_TRUE(error.contains("--bogus"));
}

TEST(ParsePrepare, ModelsDefaultsToSpace4)
{
    juce::String error;
    auto o = parsePrepare(args({"/tmp/a.flac", "--out", "/tmp/o"}), error);
    ASSERT_TRUE(o.has_value()) << error;
    EXPECT_EQ(o->models, "space4");
    EXPECT_FALSE(o->dryRun);
    EXPECT_FALSE(o->force);
    EXPECT_EQ(o->input.getFullPathName(), "/tmp/a.flac");
    EXPECT_EQ(o->out.getFullPathName(), "/tmp/o");
}

TEST(ParsePrepare, FlagsAndValuesAreParsed)
{
    juce::String error;
    auto o = parsePrepare(args({"--dry-run", "/tmp/a.flac", "--force", "--models", "x",
                                "--out", "/tmp/o", "--tools-dir", "/opt/tools"}), error);
    ASSERT_TRUE(o.has_value()) << error;
    EXPECT_TRUE(o->dryRun);
    EXPECT_TRUE(o->force);
    EXPECT_EQ(o->models, "x");
    EXPECT_EQ(o->toolsDir.getFullPathName(), "/opt/tools");
}

TEST(ParsePrepare, OptionWithoutValueIsAnError)
{
    juce::String error;
    EXPECT_FALSE(parsePrepare(args({"/tmp/a.flac", "--out"}), error).has_value());
    EXPECT_TRUE(error.contains("--out"));
}

TEST(ParsePrepare, SecondInputIsAnError)
{
    juce::String error;
    EXPECT_FALSE(parsePrepare(args({"/tmp/a.flac", "/tmp/b.flac", "--out", "/tmp/o"}), error).has_value());
    EXPECT_FALSE(error.isEmpty());
}

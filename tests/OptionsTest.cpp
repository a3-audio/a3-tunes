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

TEST(ParseSetup, SeparatorCheckoutIsRequired)
{
    juce::String error;
    EXPECT_FALSE(parseSetup(args({}), error).has_value());
    EXPECT_TRUE(error.contains("--separator"));
}

TEST(ParseSetup, ValuesAreParsedAndTheVenvDefaultsToEmpty)
{
    juce::String error;
    auto plain = parseSetup(args({"--separator", "/src/sep"}), error);
    ASSERT_TRUE(plain.has_value()) << error;
    EXPECT_EQ(plain->checkout.getFullPathName(), "/src/sep");
    EXPECT_EQ(plain->venv, juce::File());

    auto full = parseSetup(args({"--separator", "/src/sep", "--venv", "/v", "--tools-dir", "/t"}), error);
    ASSERT_TRUE(full.has_value()) << error;
    EXPECT_EQ(full->venv.getFullPathName(), "/v");
    EXPECT_EQ(full->toolsDir.getFullPathName(), "/t");
}

TEST(ParseSetup, UnknownOptionsAndStrayWordsAreErrors)
{
    juce::String error;
    EXPECT_FALSE(parseSetup(args({"--separator", "/s", "--bogus"}), error).has_value());
    EXPECT_TRUE(error.contains("--bogus"));
    EXPECT_FALSE(parseSetup(args({"--separator", "/s", "stray"}), error).has_value());
    EXPECT_TRUE(error.contains("stray"));
    EXPECT_FALSE(parseSetup(args({"--separator"}), error).has_value());
}

TEST(ParseOptions, RelativePathsResolveAgainstTheWorkingDirectory)
{
    juce::String error;
    auto cwd = juce::File::getCurrentWorkingDirectory();
    auto prepare = parsePrepare(args({"music/a.flac", "--out", "out"}), error);
    ASSERT_TRUE(prepare.has_value()) << error;
    EXPECT_EQ(prepare->input, cwd.getChildFile("music/a.flac"));
    EXPECT_EQ(prepare->out, cwd.getChildFile("out"));
    auto setup = parseSetup(args({"--separator", "sep"}), error);
    ASSERT_TRUE(setup.has_value()) << error;
    EXPECT_EQ(setup->checkout, cwd.getChildFile("sep"));
}

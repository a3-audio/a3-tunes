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

TEST(ParsePrepare, TheAnalyzeChainRunsByDefaultAndNoAnalyzeSkipsIt)
{
    juce::String error;
    auto plain = parsePrepare(args({"/tmp/a.flac", "--out", "/tmp/o"}), error);
    ASSERT_TRUE(plain.has_value()) << error;
    EXPECT_TRUE(plain->analyze) << "GUI and CLI take one path: separation, then ANALYZE";
    auto skipped = parsePrepare(args({"/tmp/a.flac", "--out", "/tmp/o", "--no-analyze"}), error);
    ASSERT_TRUE(skipped.has_value()) << error;
    EXPECT_FALSE(skipped->analyze);
}

TEST(ParsePrepare, TheEnrichStepRunsByDefaultAndNoEnrichSkipsIt)
{
    juce::String error;
    auto plain = parsePrepare(args({"/tmp/a.flac", "--out", "/tmp/o"}), error);
    ASSERT_TRUE(plain.has_value()) << error;
    EXPECT_TRUE(plain->enrich);
    auto skipped = parsePrepare(args({"/tmp/a.flac", "--out", "/tmp/o", "--no-enrich"}), error);
    ASSERT_TRUE(skipped.has_value()) << error;
    EXPECT_FALSE(skipped->enrich);
    EXPECT_TRUE(skipped->analyze);
}

TEST(ParsePrepare, TheKeyStepRunsByDefaultAndNoKeySkipsIt)
{
    juce::String error;
    auto plain = parsePrepare(args({"/tmp/a.flac", "--out", "/tmp/o"}), error);
    ASSERT_TRUE(plain.has_value()) << error;
    EXPECT_TRUE(plain->key);
    auto skipped = parsePrepare(args({"/tmp/a.flac", "--out", "/tmp/o", "--no-key"}), error);
    ASSERT_TRUE(skipped.has_value()) << error;
    EXPECT_FALSE(skipped->key);
    EXPECT_TRUE(skipped->enrich);
}

TEST(ParsePrepare, FlagsAndValuesAreParsed)
{
    juce::String error;
    auto o = parsePrepare(args({"--dry-run", "/tmp/a.flac", "--force", "--models", "x",
                                "--out", "/tmp/o", "--separator-tool", "--tools-dir", "/opt/tools"}), error);
    ASSERT_TRUE(o.has_value()) << error;
    EXPECT_TRUE(o->dryRun);
    EXPECT_TRUE(o->force);
    EXPECT_EQ(o->models, "x");
    EXPECT_TRUE(o->separatorTool);
    EXPECT_EQ(o->toolsDir.getFullPathName(), "/opt/tools");
}

TEST(ParsePrepare, TheServerIsTheDefaultAndEndpointIsTakenAsTyped)
{
    juce::String error;
    auto plain = parsePrepare(args({"/tmp/a.flac", "--out", "/tmp/o"}), error);
    ASSERT_TRUE(plain.has_value()) << error;
    EXPECT_FALSE(plain->separatorTool);
    EXPECT_TRUE(plain->endpoint.isEmpty());

    auto o = parsePrepare(args({"/tmp/a.flac", "--out", "/tmp/o", "--endpoint", "sep.example.org"}), error);
    ASSERT_TRUE(o.has_value()) << error;
    EXPECT_EQ(o->endpoint, "sep.example.org");
}

TEST(ParsePrepare, ToolsDirBelongsToTheSeparatorToolOnly)
{
    juce::String error;
    EXPECT_FALSE(parsePrepare(args({"/tmp/a.flac", "--out", "/tmp/o", "--tools-dir", "/t"}), error).has_value());
    EXPECT_TRUE(error.contains("--separator-tool")) << error;
}

TEST(ParsePrepare, EndpointAndTheSeparatorToolExcludeEachOther)
{
    juce::String error;
    EXPECT_FALSE(parsePrepare(args({"/tmp/a.flac", "--out", "/tmp/o", "--separator-tool", "--endpoint", "s.example.org"}),
                              error).has_value());
    EXPECT_TRUE(error.contains("--endpoint") && error.contains("--separator-tool")) << error;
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

TEST(ParseEvents, TheLibraryIsRequired)
{
    juce::String error;
    EXPECT_FALSE(parseEvents(args({"--replace"}), error).has_value());
    EXPECT_TRUE(error.contains("<library>")) << error;
}

TEST(ParseEvents, DefaultsAreV3NoReplaceNoDryRunAndStemDecksCache)
{
    juce::String error;
    auto o = parseEvents(args({"/tmp/lib"}), error);
    ASSERT_TRUE(o.has_value()) << error;
    EXPECT_EQ(o->library.getFullPathName(), "/tmp/lib");
    EXPECT_FALSE(o->replace);
    EXPECT_FALSE(o->dryRun);
    EXPECT_EQ(o->rules, eventrules::RuleSet::v3);
    EXPECT_TRUE(o->only.isEmpty());
    EXPECT_EQ(o->cache, defaultAnalysisCache());
    EXPECT_TRUE(defaultAnalysisCache().getFullPathName().endsWith("/.config/StemDeck/analysis.xml"));
}

TEST(ParseEvents, FlagsAndValuesAreParsed)
{
    juce::String error;
    auto o = parseEvents(args({"--dry-run", "/tmp/lib", "--replace", "--rules", "v2", "--only", "Song", "--cache", "/tmp/a.xml"}),
                         error);
    ASSERT_TRUE(o.has_value()) << error;
    EXPECT_TRUE(o->dryRun);
    EXPECT_TRUE(o->replace);
    EXPECT_EQ(o->rules, eventrules::RuleSet::v2);
    EXPECT_EQ(o->only, "Song");
    EXPECT_EQ(o->cache.getFullPathName(), "/tmp/a.xml");
    EXPECT_EQ(parseEvents(args({"/tmp/lib", "--rules", "v1"}), error)->rules, eventrules::RuleSet::v1);
}

TEST(ParseEvents, RulesV4IsAccepted)
{
    juce::String error;
    auto o = parseEvents(args({"/tmp/lib", "--rules", "v4"}), error);
    ASSERT_TRUE(o.has_value()) << error;
    EXPECT_EQ(o->rules, eventrules::RuleSet::v4);
}

TEST(ParseEvents, AnUnknownRuleSetIsAUsageError)
{
    juce::String error;
    EXPECT_FALSE(parseEvents(args({"/tmp/lib", "--rules", "v9"}), error).has_value());
    EXPECT_TRUE(error.contains("v9")) << error;
}

TEST(ParseEvents, UnknownOptionsSecondLibrariesAndMissingValuesAreErrors)
{
    juce::String error;
    EXPECT_FALSE(parseEvents(args({"/tmp/lib", "--explain"}), error).has_value());
    EXPECT_TRUE(error.contains("--explain")) << error;
    EXPECT_FALSE(parseEvents(args({"/tmp/lib", "/tmp/other"}), error).has_value());
    EXPECT_TRUE(error.contains("/tmp/other")) << error;
    EXPECT_FALSE(parseEvents(args({"/tmp/lib", "--only"}), error).has_value());
    EXPECT_TRUE(error.contains("--only")) << error;
}

TEST(CommandLineArguments, NonAsciiBytesAreReadAsUtf8NotLatin1)
{
    const char* argv[] = {"a3tunes", "add-waveform", "/music/Rh\xc3\xbbn.a3mkv"};
    const auto read = commandLineArguments(3, argv);
    ASSERT_EQ(read.size(), 2);
    EXPECT_EQ(read[1].length(), 17) << "one character for the u with a circumflex, not two";
    EXPECT_EQ((int)read[1][9], 0x00fb);
}

TEST(CommandLineArguments, APathWithAnUmlautReachesTheOptionsWhole)
{
    const char* argv[] = {"a3tunes", "add-sections", "/music/Yagya - Rigning Tv\xc3\xb6.a3mkv"};
    juce::String error;
    const auto options = parseAddSections(juce::StringArray(commandLineArguments(3, argv).begin() + 1, 1), error);
    ASSERT_TRUE(options.has_value()) << error;
    EXPECT_EQ(options->target.getFileName(), juce::String(juce::CharPointer_UTF8("Yagya - Rigning Tv\xc3\xb6.a3mkv")));
}

// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "SeparationToken.h"

#include <gtest/gtest.h>

#include <sys/stat.h>
#include <unistd.h>

namespace
{
const juce::String storedValue = "sep-StoredTokenValue-4f1c9a";
const juce::String envValue = "sep-EnvironmentTokenValue-77b2";

class SeparationTokenHome : public ::testing::Test
{
protected:
    juce::TemporaryFile temp;
    juce::File home;

    void SetUp() override
    {
        home = temp.getFile();
        ASSERT_TRUE(home.createDirectory().wasOk());
    }

    void TearDown() override { home.deleteRecursively(); }

    juce::File writeTokenFile(const juce::String& content, int mode = 0600)
    {
        auto file = separationTokenFile(home);
        EXPECT_TRUE(file.getParentDirectory().createDirectory().wasOk());
        EXPECT_TRUE(file.replaceWithText(content, false, false, nullptr));
        ::chmod(file.getFullPathName().toRawUTF8(), static_cast<mode_t>(mode));
        return file;
    }
};

juce::StringPairArray noEnvironment()
{
    juce::StringPairArray env;
    env.set("HOME", "/nowhere");
    return env;
}

juce::StringPairArray environmentWith(const juce::String& value)
{
    auto env = noEnvironment();
    env.set("A3SEP_TOKEN", value);
    return env;
}

int modeOf(const juce::File& f)
{
    struct stat st {};
    if (::stat(f.getFullPathName().toRawUTF8(), &st) != 0)
        return -1;
    return static_cast<int>(st.st_mode & 0777);
}

ino_t inodeOf(const juce::File& f)
{
    struct stat st {};
    ::stat(f.getFullPathName().toRawUTF8(), &st);
    return st.st_ino;
}
} // namespace

TEST_F(SeparationTokenHome, TheFileLivesBesideTheOtherSettings)
{
    EXPECT_EQ(separationTokenFile(home), home.getChildFile(".config/a3-tunes/separation.token"));
}

TEST_F(SeparationTokenHome, SavedFileIsOwnerOnlyInAnOwnerOnlyFolderAndReadsBack)
{
    juce::String problem;
    ASSERT_TRUE(saveSeparationToken(home, {storedValue}, problem)) << problem;

    const auto file = separationTokenFile(home);
    EXPECT_EQ(modeOf(file), 0600);
    EXPECT_EQ(modeOf(file.getParentDirectory()), 0700);

    const auto token = readSeparationToken(noEnvironment(), home, problem);
    ASSERT_TRUE(token.has_value()) << problem;
    EXPECT_EQ(token->value, storedValue);
}

TEST_F(SeparationTokenHome, SavingReplacesTheFileThroughARename)
{
    juce::String problem;
    ASSERT_TRUE(saveSeparationToken(home, {"first-value"}, problem)) << problem;
    const auto file = separationTokenFile(home);
    const auto before = inodeOf(file);

    ASSERT_TRUE(saveSeparationToken(home, {storedValue}, problem)) << problem;

    // A new inode: the content was written beside the file and renamed over it, never rewritten in place.
    EXPECT_NE(inodeOf(file), before);
    EXPECT_EQ(file.loadFileAsString().trim(), storedValue);
    EXPECT_EQ(file.getParentDirectory().findChildFiles(juce::File::findFilesAndDirectories, false, "*").size(), 1)
        << "no temporary left behind";
}

TEST_F(SeparationTokenHome, SaveTightensALooseFolder)
{
    const auto dir = separationTokenFile(home).getParentDirectory();
    ASSERT_TRUE(dir.createDirectory().wasOk());
    ::chmod(dir.getFullPathName().toRawUTF8(), 0755);

    juce::String problem;
    ASSERT_TRUE(saveSeparationToken(home, {storedValue}, problem)) << problem;
    EXPECT_EQ(modeOf(dir), 0700);
}

TEST_F(SeparationTokenHome, TheEnvironmentOverridesTheFile)
{
    writeTokenFile(storedValue + "\n");
    juce::String problem;
    const auto token = readSeparationToken(environmentWith(envValue), home, problem);
    ASSERT_TRUE(token.has_value()) << problem;
    EXPECT_EQ(token->value, envValue);
    EXPECT_EQ(separationTokenSource(environmentWith(envValue), home, problem), SeparationTokenSource::environment);
}

TEST_F(SeparationTokenHome, FileValueIsTrimmedOfLineEndAndQuotes)
{
    writeTokenFile("  \"" + storedValue + "\"\r\n");
    juce::String problem;
    const auto token = readSeparationToken(noEnvironment(), home, problem);
    ASSERT_TRUE(token.has_value()) << problem;
    EXPECT_EQ(token->value, storedValue);
}

TEST_F(SeparationTokenHome, GroupReadableFileIsRefusedWithoutItsContent)
{
    writeTokenFile(storedValue, 0640);
    juce::String problem;
    EXPECT_FALSE(readSeparationToken(noEnvironment(), home, problem).has_value());
    EXPECT_TRUE(problem.contains("separation.token")) << problem;
    EXPECT_FALSE(problem.contains(storedValue)) << problem;
}

TEST_F(SeparationTokenHome, ASymlinkedTokenFileIsRefused)
{
    auto real = home.getChildFile("elsewhere.token");
    ASSERT_TRUE(real.replaceWithText(storedValue));
    ::chmod(real.getFullPathName().toRawUTF8(), 0600);
    const auto file = separationTokenFile(home);
    ASSERT_TRUE(file.getParentDirectory().createDirectory().wasOk());
    ASSERT_EQ(::symlink(real.getFullPathName().toRawUTF8(), file.getFullPathName().toRawUTF8()), 0);

    juce::String problem;
    EXPECT_FALSE(readSeparationToken(noEnvironment(), home, problem).has_value());
    EXPECT_TRUE(problem.contains("symbolic link")) << problem;
}

TEST_F(SeparationTokenHome, AValueOutsideTheContractsAlphabetIsRefusedUnread)
{
    writeTokenFile("two words\n");
    juce::String problem;
    EXPECT_FALSE(readSeparationToken(noEnvironment(), home, problem).has_value());
    EXPECT_FALSE(problem.contains("two words")) << problem;
    EXPECT_FALSE(problem.isEmpty());
}

TEST_F(SeparationTokenHome, NothingFoundSaysHowToSetOne)
{
    juce::String problem;
    EXPECT_FALSE(readSeparationToken(noEnvironment(), home, problem).has_value());
    EXPECT_TRUE(problem.contains("A3SEP_TOKEN")) << problem;
    EXPECT_EQ(separationTokenSource(noEnvironment(), home, problem), SeparationTokenSource::missing);
}

TEST_F(SeparationTokenHome, AnUnusableHomeReadsNoFile)
{
    writeTokenFile(storedValue + "\n");
    juce::String problem;
    EXPECT_FALSE(readSeparationToken(noEnvironment(), juce::File(), problem).has_value());
    EXPECT_FALSE(problem.isEmpty());
}

TEST_F(SeparationTokenHome, SaveRefusesBadValuesWithoutEchoingThem)
{
    for (const auto& bad : {juce::String("has space-secretish"), juce::String("line\nbreak-secretish"),
                            juce::String(), juce::String::repeatedString("x", 257)})
    {
        juce::String problem;
        EXPECT_FALSE(saveSeparationToken(home, {bad}, problem));
        EXPECT_FALSE(problem.isEmpty());
        if (bad.isNotEmpty())
            EXPECT_FALSE(problem.contains(bad.substring(0, 12))) << problem;
    }
    EXPECT_FALSE(separationTokenFile(home).exists());
}

TEST(SeparationTokenAlphabet, VisibleAsciiUpTo256)
{
    EXPECT_TRUE(isValidSeparationToken("abc-DEF_123.~!"));
    EXPECT_TRUE(isValidSeparationToken(juce::String::repeatedString("x", 256)));
    EXPECT_FALSE(isValidSeparationToken(juce::String::repeatedString("x", 257)));
    EXPECT_FALSE(isValidSeparationToken(""));
    EXPECT_FALSE(isValidSeparationToken("a b"));
    EXPECT_FALSE(isValidSeparationToken("a\tb"));
    EXPECT_FALSE(isValidSeparationToken(juce::String::fromUTF8("caf\xc3\xa9")));
}

TEST_F(SeparationTokenHome, SourceTextsNameTheSourceNeverTheValue)
{
    juce::String problem;
    EXPECT_EQ(separationTokenSource(environmentWith(envValue), home, problem), SeparationTokenSource::environment);
    writeTokenFile(storedValue + "\n");
    EXPECT_EQ(separationTokenSource(noEnvironment(), home, problem), SeparationTokenSource::tokenFile);

    const auto texts = {describeSeparationTokenSource(SeparationTokenSource::environment, {}),
                        describeSeparationTokenSource(SeparationTokenSource::tokenFile, {}),
                        describeSeparationTokenSource(SeparationTokenSource::missing, "no token")};
    for (const auto& text : texts)
    {
        EXPECT_FALSE(text.contains(storedValue)) << text;
        EXPECT_FALSE(text.contains(envValue)) << text;
    }
    EXPECT_TRUE(describeSeparationTokenSource(SeparationTokenSource::environment, {}).contains("A3SEP_TOKEN"));
    EXPECT_TRUE(describeSeparationTokenSource(SeparationTokenSource::missing, "no token").contains("no token"));
}

TEST(SeparationTokenText, ToStringNeverNamesTheValue)
{
    const SeparationToken token{storedValue};
    EXPECT_FALSE(token.toString().contains(storedValue));
    EXPECT_FALSE(token.toString().contains("4f1c9a"));
    EXPECT_TRUE(token.toString().contains("hidden"));
    EXPECT_TRUE(SeparationToken{}.toString().contains("empty"));
}

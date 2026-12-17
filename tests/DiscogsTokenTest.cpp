// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
// The Discogs personal access token: the environment first, then ~/.config/a3-tunes/discogs.token (owner only).
#include "DiscogsToken.h"

#include <gtest/gtest.h>

#include <sys/stat.h>

namespace
{
class DiscogsHome : public ::testing::Test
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
        auto dir = home.getChildFile(".config/a3-tunes");
        EXPECT_TRUE(dir.createDirectory().wasOk());
        ::chmod(dir.getFullPathName().toRawUTF8(), 0700);
        auto file = dir.getChildFile("discogs.token");
        EXPECT_TRUE(file.replaceWithText(content, false, false, nullptr));
        ::chmod(file.getFullPathName().toRawUTF8(), static_cast<mode_t>(mode));
        return file;
    }
};
} // namespace

TEST_F(DiscogsHome, TheEnvironmentComesFirst)
{
    writeTokenFile("file-token\n");
    juce::StringPairArray env;
    env.set("DISCOGS_TOKEN", "env-token");
    juce::String problem;
    EXPECT_EQ(discogs::readToken(env, home, problem), std::optional<std::string>("env-token"));
}

TEST_F(DiscogsHome, TheFileIsReadAndCleaned)
{
    writeTokenFile("  \"file-token\"\r\n");
    juce::String problem;
    EXPECT_EQ(discogs::readToken({}, home, problem), std::optional<std::string>("file-token"));
}

TEST_F(DiscogsHome, AFileOthersMayReadIsRefusedByName)
{
    writeTokenFile("file-token\n", 0644);
    juce::String problem;
    EXPECT_FALSE(discogs::readToken({}, home, problem));
    EXPECT_TRUE(problem.contains("discogs.token"));
    EXPECT_FALSE(problem.contains("file-token")) << "a problem never carries the value";
}

TEST_F(DiscogsHome, NothingSetIsMissingAndSaysHowToSetIt)
{
    juce::String problem;
    EXPECT_FALSE(discogs::readToken({}, home, problem));
    EXPECT_TRUE(problem.contains("DISCOGS_TOKEN"));
    EXPECT_TRUE(problem.contains("discogs.token"));
}

TEST_F(DiscogsHome, AnEmptyFileIsMissing)
{
    writeTokenFile("\n");
    juce::String problem;
    EXPECT_FALSE(discogs::readToken({}, home, problem));
}

namespace
{
int modeOf(const juce::File& file)
{
    struct stat st {};
    return ::stat(file.getFullPathName().toRawUTF8(), &st) == 0 ? (int)(st.st_mode & 0777) : -1;
}
} // namespace

// The Settings window saves the token where readToken (and so `a3tunes enrich`) finds it.
TEST_F(DiscogsHome, ASavedTokenIsOwnerOnlyAndReadBack)
{
    juce::String problem;
    ASSERT_TRUE(discogs::saveToken(home, "  saved-token-value\n", problem)) << problem;
    const auto file = discogs::tokenFile(home);
    EXPECT_EQ(modeOf(file), 0600);
    EXPECT_EQ(modeOf(file.getParentDirectory()), 0700);
    EXPECT_EQ(discogs::readToken({}, home, problem), std::optional<std::string>("saved-token-value"));
}

TEST_F(DiscogsHome, ATokenWithSpacesOrNothingIsRefusedWithoutQuotingIt)
{
    juce::String problem;
    EXPECT_FALSE(discogs::saveToken(home, "two words", problem));
    EXPECT_FALSE(problem.contains("two words")) << "a problem never carries the value";
    EXPECT_FALSE(discogs::saveToken(home, "  ", problem));
    EXPECT_FALSE(discogs::tokenFile(home).exists());
    EXPECT_FALSE(discogs::saveToken(juce::File(), "token", problem)) << "no home, nowhere to keep it";
}

TEST_F(DiscogsHome, ARemovedTokenIsGone)
{
    juce::String problem;
    ASSERT_TRUE(discogs::saveToken(home, "saved-token-value", problem));
    EXPECT_TRUE(discogs::removeToken(home, problem)) << problem;
    EXPECT_FALSE(discogs::tokenFile(home).exists());
    EXPECT_TRUE(discogs::removeToken(home, problem)) << "nothing to remove is no failure";
}

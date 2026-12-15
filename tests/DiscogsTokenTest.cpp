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

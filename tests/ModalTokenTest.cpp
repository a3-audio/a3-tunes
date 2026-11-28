// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "ModalToken.h"
#include "TokenCommand.h"

#include <gtest/gtest.h>

#include <sys/stat.h>

namespace
{
const juce::String fileId = "ak-fileIdentifier123";
const juce::String fileSecret = "as-fileSecretValue456";
const juce::String envId = "ak-envIdentifier789";
const juce::String envSecret = "as-envSecretValue012";
const juce::String tomlId = "ak-tomlIdentifier345";
const juce::String tomlSecret = "as-tomlSecretValue678";

class TempHome : public ::testing::Test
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
        auto file = dir.getChildFile("modal.token");
        EXPECT_TRUE(file.replaceWithText(content, false, false, nullptr));
        ::chmod(file.getFullPathName().toRawUTF8(), static_cast<mode_t>(mode));
        return file;
    }

    void writeModalToml(const juce::String& content)
    {
        EXPECT_TRUE(home.getChildFile(".modal.toml").replaceWithText(content, false, false, nullptr));
    }

    juce::String ourFile() const
    {
        return "id = " + fileId + "\nsecret = " + fileSecret + "\n";
    }

    juce::String tomlFile() const
    {
        return "[other]\ntoken_id = \"ak-wrong\"\ntoken_secret = \"as-wrong\"\n\n"
               "[default]\ntoken_id = \"" + tomlId + "\"\ntoken_secret = \"" + tomlSecret + "\"\n";
    }
};

juce::StringPairArray environment(const juce::String& id, const juce::String& secret)
{
    juce::StringPairArray env;
    env.set("HOME", "/nowhere");
    env.set("MODAL_TOKEN_ID", id);
    env.set("MODAL_TOKEN_SECRET", secret);
    return env;
}

int modeOf(const juce::File& f)
{
    struct stat st {};
    if (::stat(f.getFullPathName().toRawUTF8(), &st) != 0)
        return -1;
    return static_cast<int>(st.st_mode & 0777);
}

void expectNoTokenText(const juce::String& text)
{
    for (const auto& value : { fileId, fileSecret, envId, envSecret, tomlId, tomlSecret })
        EXPECT_FALSE(text.contains(value)) << "leaked a token value";
}

juce::String readAll(std::FILE* f)
{
    std::fflush(f);
    std::rewind(f);
    juce::MemoryBlock block;
    char buffer[256];
    size_t n;
    while ((n = std::fread(buffer, 1, sizeof buffer, f)) > 0)
        block.append(buffer, n);
    return block.toString();
}

std::FILE* inputWith(const juce::String& text)
{
    auto* f = std::tmpfile();
    std::fputs(text.toRawUTF8(), f);
    std::rewind(f);
    return f;
}
}

TEST_F(TempHome, EnvironmentWinsOverFileAndToml)
{
    writeTokenFile(ourFile());
    writeModalToml(tomlFile());
    juce::String problem;
    const auto token = readToken(environment(envId, envSecret), home, problem);
    ASSERT_TRUE(token.has_value()) << problem;
    EXPECT_EQ(token->id, envId);
    EXPECT_EQ(token->secret, envSecret);
}

TEST_F(TempHome, FileWinsOverToml)
{
    writeTokenFile(ourFile());
    writeModalToml(tomlFile());
    juce::String problem;
    const auto token = readToken({}, home, problem);
    ASSERT_TRUE(token.has_value()) << problem;
    EXPECT_EQ(token->id, fileId);
    EXPECT_EQ(token->secret, fileSecret);
}

TEST_F(TempHome, TomlDefaultTableIsTheLastResort)
{
    writeModalToml(tomlFile());
    juce::String problem;
    const auto token = readToken({}, home, problem);
    ASSERT_TRUE(token.has_value()) << problem;
    EXPECT_EQ(token->id, tomlId);
    EXPECT_EQ(token->secret, tomlSecret);
}

TEST_F(TempHome, NothingFoundSaysHowToSetOne)
{
    juce::String problem;
    EXPECT_FALSE(readToken({}, home, problem).has_value());
    EXPECT_TRUE(problem.contains("a3tunes token set"));
    EXPECT_TRUE(problem.contains("MODAL_TOKEN_ID"));
}

TEST_F(TempHome, HalfSetEnvironmentIsNamedWithoutItsValue)
{
    juce::StringPairArray env;
    env.set("MODAL_TOKEN_ID", envId);
    writeTokenFile(ourFile());
    juce::String problem;
    EXPECT_FALSE(readToken(env, home, problem).has_value());
    EXPECT_TRUE(problem.contains("MODAL_TOKEN_SECRET"));
    expectNoTokenText(problem);
}

TEST_F(TempHome, FileValuesAreTrimmedOfCrlfAndQuotes)
{
    writeTokenFile("id = \"" + fileId + "\"\r\nsecret='" + fileSecret + "'\r\n\r\n");
    juce::String problem;
    const auto token = readToken({}, home, problem);
    ASSERT_TRUE(token.has_value()) << problem;
    EXPECT_EQ(token->id, fileId);
    EXPECT_EQ(token->secret, fileSecret);
}

TEST_F(TempHome, EnvironmentValuesAreTrimmedOfNewlineAndQuotes)
{
    juce::String problem;
    const auto token = readToken(environment("\"" + envId + "\"\n", envSecret + "\r\n"), home, problem);
    ASSERT_TRUE(token.has_value()) << problem;
    EXPECT_EQ(token->id, envId);
    EXPECT_EQ(token->secret, envSecret);
}

TEST_F(TempHome, TomlValuesAreTrimmedOfCrlf)
{
    writeModalToml("[default]\r\ntoken_id = \"" + tomlId + "\"\r\ntoken_secret = \"" + tomlSecret + "\"\r\n");
    juce::String problem;
    const auto token = readToken({}, home, problem);
    ASSERT_TRUE(token.has_value()) << problem;
    EXPECT_EQ(token->id, tomlId);
    EXPECT_EQ(token->secret, tomlSecret);
}

TEST_F(TempHome, GroupOrWorldReadableFileIsRefusedByName)
{
    const auto file = writeTokenFile(ourFile(), 0644);
    writeModalToml(tomlFile());
    juce::String problem;
    EXPECT_FALSE(readToken({}, home, problem).has_value());
    EXPECT_TRUE(problem.contains(file.getFullPathName()));
    EXPECT_TRUE(problem.contains("chmod 600"));
    expectNoTokenText(problem);
}

TEST_F(TempHome, GroupReadableFileIsRefused)
{
    writeTokenFile(ourFile(), 0640);
    juce::String problem;
    EXPECT_FALSE(readToken({}, home, problem).has_value());
    expectNoTokenText(problem);
}

TEST_F(TempHome, MalformedFileIsNamedWithoutItsContent)
{
    const auto file = writeTokenFile("id " + fileId + "\nsecret " + fileSecret + "\n");
    juce::String problem;
    EXPECT_FALSE(readToken({}, home, problem).has_value());
    EXPECT_TRUE(problem.contains(file.getFullPathName()));
    expectNoTokenText(problem);
}

TEST_F(TempHome, TomlWithoutDefaultTableIsNamedWithoutItsContent)
{
    writeModalToml("[other]\ntoken_id = \"" + tomlId + "\"\ntoken_secret = \"" + tomlSecret + "\"\n");
    juce::String problem;
    EXPECT_FALSE(readToken({}, home, problem).has_value());
    EXPECT_TRUE(problem.contains(".modal.toml"));
    expectNoTokenText(problem);
}

TEST_F(TempHome, SavedFileIsOwnerOnlyAndReadsBack)
{
    juce::String problem;
    ASSERT_TRUE(saveToken(home, { fileId, fileSecret }, problem)) << problem;
    const auto file = home.getChildFile(".config/a3-tunes/modal.token");
    EXPECT_EQ(file, tokenFile(home));
    EXPECT_EQ(modeOf(file), 0600);
    EXPECT_EQ(modeOf(file.getParentDirectory()), 0700);

    const auto token = readToken({}, home, problem);
    ASSERT_TRUE(token.has_value()) << problem;
    EXPECT_EQ(token->id, fileId);
    EXPECT_EQ(token->secret, fileSecret);
}

TEST_F(TempHome, SaveTightensAnExistingLooseFile)
{
    writeTokenFile("old", 0644);
    juce::String problem;
    ASSERT_TRUE(saveToken(home, { fileId, fileSecret }, problem)) << problem;
    EXPECT_EQ(modeOf(tokenFile(home)), 0600);
    EXPECT_EQ(modeOf(tokenFile(home).getParentDirectory()), 0700);
}

TEST_F(TempHome, SaveFailureNamesNoTokenText)
{
    ASSERT_TRUE(home.getChildFile(".config").replaceWithText("not a directory"));
    juce::String problem;
    EXPECT_FALSE(saveToken(home, { fileId, fileSecret }, problem));
    EXPECT_FALSE(problem.isEmpty());
    expectNoTokenText(problem);
}

TEST(ModalTokenText, ToStringNamesNeitherValue)
{
    const ModalToken token { fileId, fileSecret };
    expectNoTokenText(token.toString());
    EXPECT_FALSE(token.toString().isEmpty());
}

TEST(ModalTokenText, EnvironmentForCarriesBothValues)
{
    const auto env = environmentFor({ fileId, fileSecret });
    EXPECT_EQ(env["MODAL_TOKEN_ID"], fileId);
    EXPECT_EQ(env["MODAL_TOKEN_SECRET"], fileSecret);
    EXPECT_EQ(env.size(), 2);
}

TEST_F(TempHome, TokenSetReadsStdinAndNeverEchoes)
{
    auto* in = inputWith(fileId + "\r\n" + fileSecret + "\n");
    auto* out = std::tmpfile();
    EXPECT_EQ(runTokenSet(in, out, home), 0);
    const auto printed = readAll(out);
    std::fclose(in);
    std::fclose(out);

    expectNoTokenText(printed);
    EXPECT_TRUE(printed.contains(tokenFile(home).getFullPathName()));

    juce::String problem;
    const auto token = readToken({}, home, problem);
    ASSERT_TRUE(token.has_value()) << problem;
    EXPECT_EQ(token->id, fileId);
    EXPECT_EQ(token->secret, fileSecret);
}

TEST_F(TempHome, TokenSetRefusesAnEmptySecret)
{
    auto* in = inputWith(fileId + "\n\n");
    auto* out = std::tmpfile();
    EXPECT_NE(runTokenSet(in, out, home), 0);
    const auto printed = readAll(out);
    std::fclose(in);
    std::fclose(out);

    expectNoTokenText(printed);
    EXPECT_FALSE(tokenFile(home).exists());
}

TEST_F(TempHome, TokenCheckReportsPresentOnly)
{
    writeTokenFile(ourFile());
    auto* out = std::tmpfile();
    EXPECT_EQ(runTokenCheck({}, home, out), 0);
    const auto printed = readAll(out);
    std::fclose(out);
    EXPECT_TRUE(printed.contains("present"));
    expectNoTokenText(printed);
}

TEST_F(TempHome, TokenCheckReportsAbsent)
{
    auto* out = std::tmpfile();
    EXPECT_NE(runTokenCheck({}, home, out), 0);
    const auto printed = readAll(out);
    std::fclose(out);
    EXPECT_TRUE(printed.contains("absent"));
}

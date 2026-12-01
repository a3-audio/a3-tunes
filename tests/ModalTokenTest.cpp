// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "ModalToken.h"
#include "TokenCommand.h"

#include <gtest/gtest.h>

#include <chrono>
#include <csignal>
#include <termios.h>
#include <fcntl.h>
#include <future>
#include <stdlib.h>
#include <sys/stat.h>
#include <unistd.h>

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
    EXPECT_EQ(runModalTokenSet(in, out, home), 0);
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
    EXPECT_NE(runModalTokenSet(in, out, home), 0);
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
    EXPECT_EQ(runModalTokenCheck({}, home, out), 0);
    const auto printed = readAll(out);
    std::fclose(out);
    EXPECT_TRUE(printed.contains("present"));
    expectNoTokenText(printed);
}

TEST_F(TempHome, TokenCheckReportsAbsent)
{
    auto* out = std::tmpfile();
    EXPECT_NE(runModalTokenCheck({}, home, out), 0);
    const auto printed = readAll(out);
    std::fclose(out);
    EXPECT_TRUE(printed.contains("absent"));
}

namespace
{
juce::String profilesToml()
{
    return "[default]\ntoken_id = \"ak-defaultId\"\ntoken_secret = \"as-defaultSecret\"\n\n"
           "[work]\ntoken_id = \"" + tomlId + "\"\ntoken_secret = \"" + tomlSecret + "\"\nactive = true\n\n"
           "[chosen]\ntoken_id = \"" + fileId + "\"\ntoken_secret = \"" + fileSecret + "\"\n";
}

juce::StringPairArray profileEnvironment(const juce::String& profile)
{
    juce::StringPairArray env;
    env.set("MODAL_PROFILE", profile);
    return env;
}
}

TEST_F(TempHome, ActiveProfileWinsOverDefault)
{
    writeModalToml(profilesToml());
    juce::String problem;
    const auto token = readToken({}, home, problem);
    ASSERT_TRUE(token.has_value()) << problem;
    EXPECT_EQ(token->id, tomlId);
    EXPECT_EQ(token->secret, tomlSecret);
}

TEST_F(TempHome, ModalProfileWinsOverActive)
{
    writeModalToml(profilesToml());
    juce::String problem;
    const auto token = readToken(profileEnvironment("chosen"), home, problem);
    ASSERT_TRUE(token.has_value()) << problem;
    EXPECT_EQ(token->id, fileId);
    EXPECT_EQ(token->secret, fileSecret);
}

TEST_F(TempHome, IncompleteChosenProfileIsNamedWithoutValues)
{
    writeModalToml("[default]\ntoken_id = \"" + tomlId + "\"\ntoken_secret = \"" + tomlSecret + "\"\n\n"
                   "[half]\ntoken_id = \"" + fileId + "\"\n");
    juce::String problem;
    EXPECT_FALSE(readToken(profileEnvironment("half"), home, problem).has_value());
    EXPECT_TRUE(problem.contains(".modal.toml"));
    EXPECT_TRUE(problem.contains("half"));
    expectNoTokenText(problem);
}

TEST_F(TempHome, MissingChosenProfileIsNamed)
{
    writeModalToml(tomlFile());
    juce::String problem;
    EXPECT_FALSE(readToken(profileEnvironment("nosuch"), home, problem).has_value());
    EXPECT_TRUE(problem.contains(".modal.toml"));
    EXPECT_TRUE(problem.contains("nosuch"));
    expectNoTokenText(problem);
}

TEST_F(TempHome, DanglingSymlinkTokenFileIsRefused)
{
    auto dir = home.getChildFile(".config/a3-tunes");
    ASSERT_TRUE(dir.createDirectory().wasOk());
    const auto link = tokenFile(home);
    ASSERT_EQ(::symlink("/nonexistent/modal.token", link.getFullPathName().toRawUTF8()), 0);
    writeModalToml(tomlFile());
    juce::String problem;
    EXPECT_FALSE(readToken({}, home, problem).has_value());
    EXPECT_TRUE(problem.contains(link.getFullPathName()));
    EXPECT_TRUE(problem.contains("symbolic link"));
}

TEST_F(TempHome, SaveRejectsLineBreakOrEqualsWithoutEchoingTheValue)
{
    for (const ModalToken& bad : { ModalToken { fileId + "=x", fileSecret },
                                   ModalToken { fileId, fileSecret + "\nid = evil" },
                                   ModalToken { fileId, fileSecret + "\r" } })
    {
        juce::String problem;
        EXPECT_FALSE(saveToken(home, bad, problem));
        EXPECT_FALSE(problem.isEmpty());
        expectNoTokenText(problem);
        EXPECT_FALSE(tokenFile(home).exists());
    }
}

TEST_F(TempHome, TokenSetRejectsEqualsWithoutEchoing)
{
    auto* in = inputWith(fileId + "\n" + fileSecret + "=\n");
    auto* out = std::tmpfile();
    EXPECT_NE(runModalTokenSet(in, out, home), 0);
    const auto printed = readAll(out);
    std::fclose(in);
    std::fclose(out);
    expectNoTokenText(printed);
    EXPECT_FALSE(tokenFile(home).exists());
}

TEST_F(TempHome, SaveRefusesASymlinkedDirectory)
{
    const auto elsewhere = home.getChildFile("elsewhere");
    ASSERT_TRUE(elsewhere.createDirectory().wasOk());
    ASSERT_TRUE(home.getChildFile(".config").createDirectory().wasOk());
    const auto dir = tokenFile(home).getParentDirectory();
    ASSERT_EQ(::symlink(elsewhere.getFullPathName().toRawUTF8(), dir.getFullPathName().toRawUTF8()), 0);
    juce::String problem;
    EXPECT_FALSE(saveToken(home, { fileId, fileSecret }, problem));
    EXPECT_TRUE(problem.contains(dir.getFullPathName()));
    expectNoTokenText(problem);
    EXPECT_FALSE(elsewhere.getChildFile("modal.token").exists());
}

// Pasting "id<newline>secret<newline>" at once: both lines are already queued on the terminal
// before echo is switched off, and switching it must not discard them.
TEST_F(TempHome, TokenSetOnATerminalKeepsPastedInput)
{
    const int master = ::posix_openpt(O_RDWR | O_NOCTTY);
    ASSERT_GE(master, 0);
    ASSERT_EQ(::grantpt(master), 0);
    ASSERT_EQ(::unlockpt(master), 0);
    const int slave = ::open(::ptsname(master), O_RDWR | O_NOCTTY);
    ASSERT_GE(slave, 0);

    const auto pasted = (fileId + "\n" + fileSecret + "\n").toStdString();
    ASSERT_EQ(::write(master, pasted.data(), pasted.size()), static_cast<ssize_t>(pasted.size()));
    ::usleep(50000); // let the line discipline queue the input

    auto* in = ::fdopen(slave, "r");
    auto* out = std::tmpfile();
    auto run = std::async(std::launch::async, [&] { return runModalTokenSet(in, out, home); });
    // If the pasted lines were discarded the reads block; empty lines release them so the
    // test fails instead of hanging.
    while (run.wait_for(std::chrono::seconds(2)) != std::future_status::ready)
        ADD_FAILURE() << "token set is waiting for input that was already pasted",
            (void) ::write(master, "\n", 1);
    EXPECT_EQ(run.get(), 0);
    const auto printed = readAll(out);
    std::fclose(in);
    std::fclose(out);
    ::close(master);

    expectNoTokenText(printed);
    juce::String problem;
    const auto token = readToken({}, home, problem);
    ASSERT_TRUE(token.has_value()) << problem;
    EXPECT_EQ(token->id, fileId);
    EXPECT_EQ(token->secret, fileSecret);
}

namespace
{
volatile std::sig_atomic_t sigintSeen = 0;
extern "C" void noteSigint(int) { sigintSeen = 1; }

bool echoIsOn(int fd)
{
    termios t {};
    return ::tcgetattr(fd, &t) == 0 && (t.c_lflag & ECHO) != 0;
}
} // namespace

// Ctrl-C while the secret is typed: the terminal gets its echo back before the signal goes on
// to whatever handled it before (the default ends the program).
TEST_F(TempHome, TokenSetRestoresEchoWhenInterrupted)
{
    struct sigaction note {}, before {};
    note.sa_handler = noteSigint;
    sigemptyset(&note.sa_mask);
    sigaction(SIGINT, &note, &before);
    sigintSeen = 0;

    const int master = ::posix_openpt(O_RDWR | O_NOCTTY);
    ASSERT_GE(master, 0);
    ASSERT_EQ(::grantpt(master), 0);
    ASSERT_EQ(::unlockpt(master), 0);
    const int slave = ::open(::ptsname(master), O_RDWR | O_NOCTTY);
    ASSERT_GE(slave, 0);
    ASSERT_TRUE(echoIsOn(slave));

    auto* in = ::fdopen(slave, "r");
    auto* out = std::tmpfile();
    auto run = std::async(std::launch::async, [&] { return runModalTokenSet(in, out, home); });
    for (int waited = 0; echoIsOn(slave) && waited < 5000; waited += 10)
        ::usleep(10000);
    ASSERT_FALSE(echoIsOn(slave)) << "token set never switched echo off";

    ::raise(SIGINT);
    EXPECT_TRUE(echoIsOn(slave)) << "echo stays off after Ctrl-C";
    EXPECT_EQ(sigintSeen, 1) << "the signal must reach the earlier handler";

    const std::string lines = "\n\n";
    (void) ::write(master, lines.data(), lines.size());
    run.get();
    std::fclose(in);
    std::fclose(out);
    ::close(master);
    sigaction(SIGINT, &before, nullptr);
}

// HOME unset or relative: prepare passes an empty home. Token files in the working directory
// must not be taken for the user's.
TEST_F(TempHome, AnUnusableHomeReadsNoTokenFiles)
{
    writeTokenFile(ourFile());
    writeModalToml(tomlFile());
    const auto before = juce::File::getCurrentWorkingDirectory();
    ASSERT_TRUE(home.setAsCurrentWorkingDirectory());

    juce::String problem;
    const auto none = readToken({}, juce::File(), problem);
    const auto noneProblem = problem;
    const auto fromEnv = readToken(environment(envId, envSecret), juce::File(), problem);
    before.setAsCurrentWorkingDirectory();

    EXPECT_FALSE(none.has_value()) << "a token file in the working directory was read";
    EXPECT_TRUE(noneProblem.contains("no Modal token")) << noneProblem;
    ASSERT_TRUE(fromEnv.has_value()) << problem;
    EXPECT_EQ(fromEnv->id, envId);
}

// Where the token comes from, for the Settings window: the source, never a value.
TEST_F(TempHome, TokenSourceNamesWhereTheTokenIsFound)
{
    juce::String problem;
    EXPECT_EQ(tokenSource({}, home, problem), TokenSource::missing);
    EXPECT_FALSE(problem.isEmpty());

    writeModalToml(tomlFile());
    EXPECT_EQ(tokenSource({}, home, problem), TokenSource::modalToml);
    EXPECT_TRUE(problem.isEmpty()) << problem;

    writeTokenFile(ourFile());
    EXPECT_EQ(tokenSource({}, home, problem), TokenSource::tokenFile);

    EXPECT_EQ(tokenSource(environment(envId, envSecret), home, problem), TokenSource::environment);
}

TEST_F(TempHome, TokenSourceTextsCarryNoValue)
{
    writeTokenFile(ourFile(), 0644);
    juce::String problem;
    EXPECT_EQ(tokenSource({}, home, problem), TokenSource::missing) << "a loose file is refused, as readToken does";
    const auto missing = describeTokenSource(TokenSource::missing, problem);
    EXPECT_TRUE(missing.startsWith("missing")) << missing;
    expectNoTokenText(missing);

    EXPECT_EQ(describeTokenSource(TokenSource::environment, {}), "found via env (MODAL_TOKEN_ID, MODAL_TOKEN_SECRET)");
    EXPECT_EQ(describeTokenSource(TokenSource::tokenFile, {}), "found via token file (~/.config/a3-tunes/modal.token)");
    EXPECT_EQ(describeTokenSource(TokenSource::modalToml, {}), "found via ~/.modal.toml");
}

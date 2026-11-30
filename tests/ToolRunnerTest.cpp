// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "FakeToolRunner.h"
#include "ToolRunner.h"

#include <gtest/gtest.h>

#include <csignal>
#include <stdlib.h>
#include <chrono>
#include <thread>
#include <unistd.h>

namespace
{
juce::File fakeTool(const juce::String& name)
{
    return juce::File(A3T_FAKE_TOOLS_DIR).getChildFile(name);
}

const juce::String secretValue = "as-SecretShouldNeverAppear42";

// A zombie counts as gone: it has exited and only waits to be reaped.
bool processAlive(pid_t pid)
{
    if (kill(pid, 0) != 0)
        return false;
    auto stat = juce::File("/proc/" + juce::String((int)pid) + "/stat").loadFileAsString();
    auto afterName = stat.fromLastOccurrenceOf(")", false, false).trim();
    return !afterName.startsWith("Z");
}

template <typename Condition>
bool waitUntil(Condition condition, int limitMs = 2000)
{
    for (int waited = 0; waited <= limitMs; waited += 20)
    {
        if (condition())
            return true;
        std::this_thread::sleep_for(std::chrono::milliseconds(20));
    }
    return false;
}
} // namespace

TEST(ToolRunner, CapturesStdoutStderrAndExitCode)
{
    auto r = runTool(fakeTool("fail.sh"), {}, {}, 5000);
    EXPECT_EQ(r.exitCode, 7);
    EXPECT_EQ(r.out.trim(), "to-stdout");
    EXPECT_EQ(r.err.trim(), "to-stderr");
    EXPECT_FALSE(r.timedOut);
}

TEST(ToolRunner, PassesArgumentsInOrder)
{
    auto r = runTool(fakeTool("echo-args.sh"), {"one", "two words"}, {}, 5000);
    EXPECT_EQ(r.exitCode, 0);
    EXPECT_TRUE(r.out.trim().endsWith("echo-args.sh one two words"));
}

TEST(ToolRunner, ExtraEnvironmentReachesChildButNotArguments)
{
    juce::StringPairArray env;
    env.set("A3T_TEST_VAR", secretValue);
    auto r = runTool(fakeTool("echo-args.sh"), {"x"}, env, 5000);
    EXPECT_FALSE(r.out.contains(secretValue));

    auto seen = runTool(fakeTool("print-env.sh"), {}, env, 5000);
    EXPECT_EQ(seen.out.trim(), "var=***"); // arrived, and came back redacted
}

TEST(ToolRunner, EnvironmentIsNotLeftInTheParent)
{
    juce::StringPairArray env;
    env.set("A3T_TEST_VAR", secretValue);
    runTool(fakeTool("print-env.sh"), {}, env, 5000);
    EXPECT_EQ(getenv("A3T_TEST_VAR"), nullptr);
    EXPECT_EQ(runTool(fakeTool("print-env.sh"), {}, {}, 5000).out.trim(), "var=");
}

TEST(ToolRunner, EnvironmentValuesAreRedactedFromOutput)
{
    juce::StringPairArray env;
    env.set("A3T_TEST_VAR", secretValue);

    auto failing = runTool(fakeTool("leak-env-stderr.sh"), {}, env, 5000);
    EXPECT_EQ(failing.exitCode, 1);
    EXPECT_FALSE((failing.out + failing.err).contains(secretValue));
    EXPECT_TRUE(failing.err.contains("***"));

    auto leaking = runTool(fakeTool("print-env.sh"), {}, env, 5000);
    EXPECT_FALSE(leaking.out.contains(secretValue));

    auto missing = runTool(fakeTool("does-not-exist"), {}, env, 5000);
    EXPECT_FALSE(missing.err.contains(secretValue));
}

TEST(ToolRunner, TimeoutIsEnforcedAfterTheToolClosesItsOutput)
{
    auto start = std::chrono::steady_clock::now();
    auto r = runTool(fakeTool("close-and-sleep.sh"), {}, {}, 500);
    auto elapsed = std::chrono::steady_clock::now() - start;
    EXPECT_TRUE(r.timedOut);
    EXPECT_LT(elapsed, std::chrono::seconds(5));
}

TEST(ToolRunner, EnvironmentKeysAreComparedExactly)
{
    setenv("A3T_lower", "parent-value", 1);
    juce::StringPairArray env;
    env.set("A3T_LOWER", "extra");
    auto r = runTool(fakeTool("print-env-case.sh"), {}, env, 5000);
    unsetenv("A3T_lower");
    EXPECT_EQ(r.out.trim(), "case=parent-value");
}

TEST(ToolRunner, MalformedEnvironmentKeysAreIgnored)
{
    juce::StringPairArray env;
    env.set("A3T_TEST_VAR=x", "y");
    env.set("", "z");
    auto r = runTool(fakeTool("print-env.sh"), {}, env, 5000);
    EXPECT_EQ(r.out.trim(), "var=");
}

TEST(ToolRunner, MissingExecutableIsAFailureWithAMessage)
{
    auto r = runTool(fakeTool("does-not-exist"), {}, {}, 5000);
    EXPECT_EQ(r.exitCode, -1);
    EXPECT_FALSE(r.timedOut);
    EXPECT_TRUE(r.err.contains("does-not-exist"));
}

TEST(ToolRunner, TimeoutKillsTheChildAndItsDescendants)
{
    juce::TemporaryFile pidFile;
    auto start = std::chrono::steady_clock::now();
    auto r = runTool(fakeTool("hang-with-child.sh"), {pidFile.getFile().getFullPathName()}, {}, 500);
    auto elapsed = std::chrono::steady_clock::now() - start;

    EXPECT_TRUE(r.timedOut);
    EXPECT_NE(r.exitCode, 0);
    EXPECT_LT(elapsed, std::chrono::seconds(10));

    ASSERT_TRUE(waitUntil([&] { return pidFile.getFile().loadFileAsString().trim().isNotEmpty(); }));
    auto grandchild = (pid_t)pidFile.getFile().loadFileAsString().trim().getIntValue();
    ASSERT_GT(grandchild, 1);
    EXPECT_TRUE(waitUntil([&] { return !processAlive(grandchild); }));
}

TEST(ToolRunner, FakeRunnerRecordsCallsAndReturnsScriptedResults)
{
    FakeToolRunner fake;
    ToolResult scripted;
    scripted.exitCode = 3;
    scripted.out = "hello";
    fake.scripted.push_back(scripted);

    ToolRunner& runner = fake;
    juce::StringPairArray env;
    env.set("K", "V");
    auto r = runner.run(juce::File("/bin/tool"), {"a"}, env, 99);

    EXPECT_EQ(r.exitCode, 3);
    EXPECT_EQ(r.out, "hello");
    ASSERT_EQ(fake.calls.size(), 1u);
    EXPECT_EQ(fake.calls[0].args[0], "a");
    EXPECT_EQ(fake.calls[0].environment["K"], "V");
    EXPECT_EQ(fake.calls[0].timeoutMs, 99);
}

namespace
{
struct PathGuard
{
    juce::String saved = juce::SystemStats::getEnvironmentVariable("PATH", {});
    explicit PathGuard(const juce::String& value) { setenv("PATH", value.toRawUTF8(), 1); }
    ~PathGuard() { setenv("PATH", saved.toRawUTF8(), 1); }
};
} // namespace

TEST(FindTool, ExplicitToolsDirWinsOverPath)
{
    juce::File explicitDir(juce::File(A3T_FAKE_TOOLS_DIR));
    juce::TemporaryFile pathDirTemp;
    auto pathDir = pathDirTemp.getFile();
    ASSERT_TRUE(pathDir.createDirectory().wasOk());
    ASSERT_TRUE(pathDir.getChildFile("echo-args.sh").create().wasOk());
    pathDir.getChildFile("echo-args.sh").setExecutePermission(true);

    PathGuard guard(pathDir.getFullPathName());
    auto found = findTool("echo-args.sh", explicitDir);
    ASSERT_TRUE(found.has_value());
    EXPECT_EQ(found->getParentDirectory(), explicitDir);

    auto viaPath = findTool("echo-args.sh", juce::File());
    ASSERT_TRUE(viaPath.has_value());
    EXPECT_EQ(viaPath->getParentDirectory(), pathDir);
    pathDir.deleteRecursively();
}

TEST(FindTool, UnknownToolIsNullopt)
{
    PathGuard guard("/nonexistent-dir");
    EXPECT_FALSE(findTool("no-such-tool-a3t", juce::File()).has_value());
}

TEST(FindTool, NonExecutableFileIsSkipped)
{
    juce::TemporaryFile dirTemp;
    auto dir = dirTemp.getFile();
    ASSERT_TRUE(dir.createDirectory().wasOk());
    ASSERT_TRUE(dir.getChildFile("plain").create().wasOk());
    dir.getChildFile("plain").setExecutePermission(false);
    PathGuard guard("/nonexistent-dir");
    EXPECT_FALSE(findTool("plain", dir).has_value());
    dir.deleteRecursively();
}

TEST(FindTool, RelativePathEntriesAreSkipped)
{
    auto toolsDir = juce::File(A3T_FAKE_TOOLS_DIR);
    auto previous = juce::File::getCurrentWorkingDirectory();
    ASSERT_TRUE(toolsDir.getParentDirectory().setAsCurrentWorkingDirectory());
    {
        PathGuard guard("fake-tools");
        EXPECT_FALSE(findTool("echo-args.sh", juce::File()).has_value());
    }
    previous.setAsCurrentWorkingDirectory();
}

namespace
{
juce::File makeToolDir(const juce::File& parent, const juce::String& dirName, const juce::String& toolName)
{
    auto dir = parent.getChildFile(dirName);
    EXPECT_TRUE(dir.createDirectory().wasOk());
    auto tool = dir.getChildFile(toolName);
    EXPECT_TRUE(tool.create().wasOk());
    tool.setExecutePermission(true);
    return dir;
}
} // namespace

TEST(FindTool, PackageDirsAreSearchedAfterPathTunesBeforeStemDeck)
{
    juce::TemporaryFile rootTemp;
    auto root = rootTemp.getFile();
    ASSERT_TRUE(root.createDirectory().wasOk());
    auto pathDir = makeToolDir(root, "path", "in-path-and-tunes");
    auto tunesDir = makeToolDir(root, "a3tunes", "in-path-and-tunes");
    makeToolDir(root, "a3tunes", "in-tunes-and-stemdeck");
    auto stemdeckDir = makeToolDir(root, "stemdeck", "in-tunes-and-stemdeck");
    makeToolDir(root, "stemdeck", "in-stemdeck-only");
    const juce::Array<juce::File> packageDirs { tunesDir, stemdeckDir };

    PathGuard guard(pathDir.getFullPathName());
    auto viaPath = findTool("in-path-and-tunes", juce::File(), packageDirs);
    ASSERT_TRUE(viaPath.has_value());
    EXPECT_EQ(viaPath->getParentDirectory(), pathDir);

    auto viaTunes = findTool("in-tunes-and-stemdeck", juce::File(), packageDirs);
    ASSERT_TRUE(viaTunes.has_value());
    EXPECT_EQ(viaTunes->getParentDirectory(), tunesDir);

    auto viaStemDeck = findTool("in-stemdeck-only", juce::File(), packageDirs);
    ASSERT_TRUE(viaStemDeck.has_value());
    EXPECT_EQ(viaStemDeck->getParentDirectory(), stemdeckDir);

    EXPECT_FALSE(findTool("in-no-dir", juce::File(), packageDirs).has_value());
    root.deleteRecursively();
}

TEST(FindTool, PackageDirsDefaultToTunesThenStemDeck)
{
    const auto dirs = packageToolDirs();
    ASSERT_EQ(dirs.size(), 2);
    EXPECT_EQ(dirs[0], juce::File("/usr/lib/a3tunes"));
    EXPECT_EQ(dirs[1], juce::File("/usr/lib/stemdeck"));
}

TEST(ToolRunner, RedactionReplacesTheLongestValueFirst)
{
    juce::StringPairArray env;
    env.set("SHORT", "abc");
    env.set("LONG", "abcdef");
    EXPECT_EQ(redactValues("x abcdef y abc", env), "x *** y ***");
}

TEST(ToolRunner, AChildReapedElsewhereHasAnUnknownExitCode)
{
    // With SIGCHLD ignored the kernel reaps the child itself, so waitpid ends in ECHILD and the
    // real status is lost: that must not read as success.
    auto previous = signal(SIGCHLD, SIG_IGN);
    auto r = runTool(fakeTool("fail.sh"), {}, {}, 5000);
    signal(SIGCHLD, previous);
    EXPECT_EQ(r.exitCode, -1);
}

TEST(ToolRunner, TimeoutKillsAChildThatLeftItsProcessGroup)
{
    auto start = std::chrono::steady_clock::now();
    auto r = runTool(fakeTool("leave-group-and-sleep.sh"), {}, {}, 1000);
    auto elapsed = std::chrono::steady_clock::now() - start;
    EXPECT_TRUE(r.timedOut);
    EXPECT_EQ(r.exitCode, -1);
    EXPECT_LT(elapsed, std::chrono::seconds(10));
}

TEST(ToolRunner, ModalCredentialsAreNotInheritedUnlessPassed)
{
    setenv("MODAL_TOKEN_ID", "ak-inherited", 1);
    setenv("MODAL_TOKEN_SECRET", "as-inherited", 1);
    setenv("MODAL_PROFILE", "inherited", 1);

    auto none = runTool(fakeTool("print-modal-env.sh"), {}, {}, 5000);
    juce::StringPairArray token;
    token.set("MODAL_TOKEN_ID", "ak-explicit");
    token.set("MODAL_TOKEN_SECRET", "as-explicit");
    auto passed = runTool(fakeTool("print-modal-env.sh"), {}, token, 5000);

    unsetenv("MODAL_TOKEN_ID");
    unsetenv("MODAL_TOKEN_SECRET");
    unsetenv("MODAL_PROFILE");
    EXPECT_EQ(none.out.trim(), "MODAL_TOKEN_ID=unset\nMODAL_TOKEN_SECRET=unset\nMODAL_PROFILE=unset");
    EXPECT_EQ(passed.out.trim(), "MODAL_TOKEN_ID=set\nMODAL_TOKEN_SECRET=set\nMODAL_PROFILE=unset");
}

TEST(ToolRunner, AnInterruptStopsTheRunningToolAndItsDescendants)
{
    juce::TemporaryFile pidFile;
    clearInterrupt();
    std::thread interrupter([&] {
        waitUntil([&] { return pidFile.getFile().loadFileAsString().trim().isNotEmpty(); }, 10000);
        requestInterrupt();
    });
    auto start = std::chrono::steady_clock::now();
    auto r = runTool(fakeTool("hang-with-child.sh"), {pidFile.getFile().getFullPathName()}, {}, 30000);
    auto elapsed = std::chrono::steady_clock::now() - start;
    interrupter.join();
    clearInterrupt();

    EXPECT_TRUE(r.interrupted);
    EXPECT_FALSE(r.timedOut);
    EXPECT_EQ(r.exitCode, -1);
    EXPECT_LT(elapsed, std::chrono::seconds(10));
    auto grandchild = (pid_t)pidFile.getFile().loadFileAsString().trim().getIntValue();
    ASSERT_GT(grandchild, 1);
    EXPECT_TRUE(waitUntil([&] { return !processAlive(grandchild); }));
}

TEST(ToolRunner, SigtermAndSigintSetTheInterruptFlag)
{
    struct sigaction oldInt {}, oldTerm {};
    sigaction(SIGINT, nullptr, &oldInt);
    sigaction(SIGTERM, nullptr, &oldTerm);
    installInterruptHandlers();

    clearInterrupt();
    raise(SIGTERM);
    EXPECT_TRUE(interruptRequested());
    clearInterrupt();
    raise(SIGINT);
    EXPECT_TRUE(interruptRequested());
    clearInterrupt();

    sigaction(SIGINT, &oldInt, nullptr);
    sigaction(SIGTERM, &oldTerm, nullptr);
}

TEST(ToolRunner, AnInterruptBeforeTheStartStartsNothing)
{
    // A missing executable shows which path was taken: a spawn attempt would report
    // "cannot start", the interrupt check before it reports interrupted.
    requestInterrupt();
    auto r = runTool(juce::File("/nonexistent/a3tunes-no-such-tool"), {}, {}, 5000);
    clearInterrupt();
    EXPECT_TRUE(r.interrupted);
    EXPECT_EQ(r.exitCode, -1);
    EXPECT_FALSE(r.err.contains("cannot start")) << r.err;
}

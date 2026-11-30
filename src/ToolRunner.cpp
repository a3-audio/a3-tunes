// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "ToolRunner.h"

#include <algorithm>
#include <cerrno>
#include <chrono>
#include <csignal>
#include <cstring>
#include <fcntl.h>
#include <poll.h>
#include <spawn.h>
#include <set>
#include <string>
#include <sys/wait.h>
#include <unistd.h>
#include <vector>

extern char** environ;

namespace
{
using Clock = std::chrono::steady_clock;

struct Pipe
{
    int readEnd = -1, writeEnd = -1;

    bool open()
    {
        int fds[2];
        if (pipe2(fds, O_CLOEXEC) != 0)
            return false;
        readEnd = fds[0];
        writeEnd = fds[1];
        return true;
    }

    static void closeFd(int& fd)
    {
        if (fd >= 0)
            close(fd);
        fd = -1;
    }

    ~Pipe()
    {
        closeFd(readEnd);
        closeFd(writeEnd);
    }
};

bool usableKey(const juce::String& key)
{
    return key.isNotEmpty() && !key.contains("=");
}

// The parent's environment with `extra` overriding same-named entries (keys compared exactly).
// Entries with an empty key or a key containing '=' are ignored. Modal credentials are never
// inherited: a child gets them only when the caller passes them in `extra`.
std::vector<std::string> buildEnvironment(const juce::StringPairArray& extra)
{
    std::set<std::string> overridden = {"MODAL_TOKEN_ID", "MODAL_TOKEN_SECRET", "MODAL_PROFILE"};
    for (const auto& key : extra.getAllKeys())
        if (usableKey(key))
            overridden.insert(key.toStdString());

    std::vector<std::string> result;
    for (char** e = environ; e != nullptr && *e != nullptr; ++e)
    {
        std::string entry(*e);
        if (overridden.count(entry.substr(0, entry.find('='))) == 0)
            result.push_back(entry);
    }
    for (const auto& key : extra.getAllKeys())
        if (usableKey(key))
            result.push_back((key + "=" + extra[key]).toStdString());
    return result;
}

// Status value meaning "the exit status is unknown": someone else reaped the child (ECHILD).
constexpr int statusUnknown = -1;

bool reapIfExited(pid_t pid, int& status)
{
    pid_t r;
    do
        r = waitpid(pid, &status, WNOHANG);
    while (r < 0 && errno == EINTR);
    if (r < 0)
        status = statusUnknown; // ECHILD: nothing left to wait for, and no status to report
    return r == pid || r < 0;
}

// Polls for the child's exit for up to `limitMs`.
bool reapWithin(pid_t pid, int& status, int limitMs)
{
    for (int waited = 0; waited <= limitMs; waited += 5)
    {
        if (reapIfExited(pid, status))
            return true;
        usleep(5000);
    }
    return false;
}

std::vector<char*> pointersTo(std::vector<std::string>& strings)
{
    std::vector<char*> pointers;
    for (auto& s : strings)
        pointers.push_back(s.data());
    pointers.push_back(nullptr);
    return pointers;
}

// Appends what is readable now; false once the pipe is at end of file.
bool drain(int fd, juce::MemoryOutputStream& sink)
{
    char buffer[4096];
    for (;;)
    {
        auto n = read(fd, buffer, sizeof buffer);
        if (n > 0)
            sink.write(buffer, (size_t)n);
        else if (n == 0)
            return false;
        else
            return errno == EAGAIN || errno == EINTR;
    }
}

int exitCodeOf(int status)
{
    return status != statusUnknown && WIFEXITED(status) ? WEXITSTATUS(status) : -1;
}

// Kills the tool's process group, which also takes the descendants that stayed in it; a tool
// that moved itself into another group is killed on its own after a grace period.
// Returns whether the tool was reaped.
bool killAndReap(pid_t pid, int& status)
{
    kill(-pid, SIGKILL);
    if (reapWithin(pid, status, 1000))
        return true;
    kill(pid, SIGKILL);
    return reapWithin(pid, status, 5000);
}

ToolResult startFailure(const juce::File& exe)
{
    ToolResult result;
    result.err = "cannot start " + exe.getFullPathName();
    return result;
}
} // namespace

ToolResult ProcessToolRunner::run(const juce::File& exe,
                                  const juce::StringArray& args,
                                  const juce::StringPairArray& extraEnvironment,
                                  int timeoutMs)
{
    // Ctrl-C while the caller was still preparing (finding tools, reading the token) starts nothing.
    if (interruptRequested())
    {
        ToolResult interrupted;
        interrupted.interrupted = true;
        return interrupted;
    }

    Pipe outPipe, errPipe;
    if (!outPipe.open() || !errPipe.open())
        return startFailure(exe);

    std::vector<std::string> argvStrings{exe.getFullPathName().toStdString()};
    for (const auto& a : args)
        argvStrings.push_back(a.toStdString());
    auto argv = pointersTo(argvStrings);
    auto envStrings = buildEnvironment(extraEnvironment);
    auto envp = pointersTo(envStrings);

    posix_spawn_file_actions_t actions;
    posix_spawnattr_t attributes;
    posix_spawn_file_actions_init(&actions);
    posix_spawnattr_init(&attributes);
    posix_spawn_file_actions_adddup2(&actions, outPipe.writeEnd, 1);
    posix_spawn_file_actions_adddup2(&actions, errPipe.writeEnd, 2);
    posix_spawn_file_actions_addopen(&actions, 0, "/dev/null", O_RDONLY, 0);
    posix_spawnattr_setflags(&attributes, POSIX_SPAWN_SETPGROUP);
    posix_spawnattr_setpgroup(&attributes, 0);

    pid_t pid = 0;
    auto spawnError = posix_spawn(&pid, argvStrings[0].c_str(), &actions, &attributes,
                                  argv.data(), envp.data());
    posix_spawn_file_actions_destroy(&actions);
    posix_spawnattr_destroy(&attributes);
    if (spawnError != 0)
        return startFailure(exe);

    Pipe::closeFd(outPipe.writeEnd);
    Pipe::closeFd(errPipe.writeEnd);
    fcntl(outPipe.readEnd, F_SETFL, O_NONBLOCK);
    fcntl(errPipe.readEnd, F_SETFL, O_NONBLOCK);

    juce::MemoryOutputStream out, err;
    ToolResult result;
    const auto deadline = Clock::now() + std::chrono::milliseconds(timeoutMs);
    bool outOpen = true, errOpen = true, exited = false;
    int status = 0;

    while (!exited)
    {
        if (interruptRequested())
        {
            result.interrupted = true;
            break;
        }
        if (Clock::now() >= deadline)
        {
            result.timedOut = true;
            break;
        }
        pollfd fds[2] = {{outOpen ? outPipe.readEnd : -1, POLLIN, 0},
                         {errOpen ? errPipe.readEnd : -1, POLLIN, 0}};
        poll(fds, 2, 20); // with both pipes closed this is the short sleep between waitpid checks
        if (outOpen)
            outOpen = drain(outPipe.readEnd, out);
        if (errOpen)
            errOpen = drain(errPipe.readEnd, err);
        exited = reapIfExited(pid, status);
    }

    // Only a timed-out or interrupted tool is killed. One that exited on its own may leave
    // descendants running; they are not ours to kill.
    if (result.timedOut || result.interrupted)
        killAndReap(pid, status); // a tool that cannot be reaped even then stays a zombie
    // The tool is gone; take what it wrote last. Descendants that outlive it and keep the pipes
    // open must not hold us here, so this reads once without waiting.
    drain(outPipe.readEnd, out);
    drain(errPipe.readEnd, err);

    result.exitCode = result.timedOut || result.interrupted ? -1 : exitCodeOf(status);
    result.out = redactValues(out.toUTF8(), extraEnvironment);
    result.err = redactValues(err.toUTF8(), extraEnvironment);
    return result;
}

juce::String redactValues(juce::String text, const juce::StringPairArray& values)
{
    std::vector<juce::String> secrets;
    for (const auto& key : values.getAllKeys())
        if (values[key].isNotEmpty())
            secrets.push_back(values[key]);
    std::sort(secrets.begin(), secrets.end(),
              [](const juce::String& a, const juce::String& b) { return a.length() > b.length(); });
    for (const auto& secret : secrets)
        text = text.replace(secret, "***");
    return text;
}

ToolResult runTool(const juce::File& exe,
                   const juce::StringArray& args,
                   const juce::StringPairArray& extraEnvironment,
                   int timeoutMs)
{
    return ProcessToolRunner().run(exe, args, extraEnvironment, timeoutMs);
}

juce::Array<juce::File> packageToolDirs()
{
    return { juce::File("/usr/lib/a3tunes"), juce::File("/usr/lib/stemdeck") };
}

std::optional<juce::File> findTool(const juce::String& name, const juce::File& toolsDir,
                                   const juce::Array<juce::File>& packageDirs)
{
    auto usable = [](const juce::File& f) { return f.existsAsFile() && access(f.getFullPathName().toRawUTF8(), X_OK) == 0; };

    if (toolsDir != juce::File() && toolsDir.isDirectory() && usable(toolsDir.getChildFile(name)))
        return toolsDir.getChildFile(name);

    auto path = juce::SystemStats::getEnvironmentVariable("PATH", {});
    for (const auto& dir : juce::StringArray::fromTokens(path, ":", ""))
        if (juce::File::isAbsolutePath(dir) && usable(juce::File(dir).getChildFile(name)))
            return juce::File(dir).getChildFile(name);

    for (const auto& dir : packageDirs)
        if (usable(dir.getChildFile(name)))
            return dir.getChildFile(name);
    return std::nullopt;
}

juce::String lastLines(const juce::String& text, int count)
{
    auto lines = juce::StringArray::fromLines(text.trim());
    lines.removeRange(0, lines.size() - count);
    return lines.joinIntoString("\n");
}

namespace
{
volatile std::sig_atomic_t interruptFlag = 0;

extern "C" void onInterruptSignal(int)
{
    interruptFlag = 1;
}
} // namespace

void installInterruptHandlers()
{
    struct sigaction action {};
    action.sa_handler = onInterruptSignal;
    sigemptyset(&action.sa_mask);
    sigaction(SIGINT, &action, nullptr);
    sigaction(SIGTERM, &action, nullptr);
}

void requestInterrupt()
{
    interruptFlag = 1;
}

bool interruptRequested()
{
    return interruptFlag != 0;
}

void clearInterrupt()
{
    interruptFlag = 0;
}

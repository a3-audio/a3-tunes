// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "ToolRunner.h"

#include <cerrno>
#include <chrono>
#include <csignal>
#include <cstring>
#include <fcntl.h>
#include <poll.h>
#include <spawn.h>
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

// The parent's environment with `extra` overriding same-named entries.
std::vector<std::string> buildEnvironment(const juce::StringPairArray& extra)
{
    std::vector<std::string> result;
    for (char** e = environ; e != nullptr && *e != nullptr; ++e)
    {
        const juce::String entry = juce::String::fromUTF8(*e);
        if (!extra.containsKey(entry.upToFirstOccurrenceOf("=", false, false)))
            result.emplace_back(*e);
    }
    for (const auto& key : extra.getAllKeys())
        result.push_back((key + "=" + extra[key]).toStdString());
    return result;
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
    return WIFEXITED(status) ? WEXITSTATUS(status) : -1;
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

    while (!exited && (outOpen || errOpen))
    {
        if (Clock::now() >= deadline)
        {
            result.timedOut = true;
            break;
        }
        pollfd fds[2] = {{outOpen ? outPipe.readEnd : -1, POLLIN, 0},
                         {errOpen ? errPipe.readEnd : -1, POLLIN, 0}};
        poll(fds, 2, 20);
        if (outOpen)
            outOpen = drain(outPipe.readEnd, out);
        if (errOpen)
            errOpen = drain(errPipe.readEnd, err);
        exited = waitpid(pid, &status, WNOHANG) == pid;
    }

    if (result.timedOut)
        kill(-pid, SIGKILL);
    if (!exited)
        exited = waitpid(pid, &status, 0) == pid;
    // The tool is gone; take what it wrote last. Descendants that outlive it and keep the pipes
    // open must not hold us here, so this reads once without waiting.
    drain(outPipe.readEnd, out);
    drain(errPipe.readEnd, err);

    result.exitCode = result.timedOut ? -1 : exitCodeOf(status);
    result.out = out.toUTF8();
    result.err = err.toUTF8();
    return result;
}

ToolResult runTool(const juce::File& exe,
                   const juce::StringArray& args,
                   const juce::StringPairArray& extraEnvironment,
                   int timeoutMs)
{
    return ProcessToolRunner().run(exe, args, extraEnvironment, timeoutMs);
}

std::optional<juce::File> findTool(const juce::String& name, const juce::File& toolsDir)
{
    auto usable = [](const juce::File& f) { return f.existsAsFile() && access(f.getFullPathName().toRawUTF8(), X_OK) == 0; };

    if (toolsDir != juce::File() && toolsDir.isDirectory() && usable(toolsDir.getChildFile(name)))
        return toolsDir.getChildFile(name);

    auto path = juce::SystemStats::getEnvironmentVariable("PATH", {});
    for (const auto& dir : juce::StringArray::fromTokens(path, ":", ""))
        if (dir.isNotEmpty() && usable(juce::File(dir).getChildFile(name)))
            return juce::File(dir).getChildFile(name);

    if (usable(juce::File("/usr/lib/stemdeck").getChildFile(name)))
        return juce::File("/usr/lib/stemdeck").getChildFile(name);
    return std::nullopt;
}

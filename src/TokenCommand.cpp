// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "TokenCommand.h"

#include "ModalToken.h"

#include <string>
#include <termios.h>
#include <unistd.h>

extern char** environ;

namespace
{
constexpr int exitOk = 0;
constexpr int exitFailure = 2;

// Turns terminal echo off for its lifetime when `in` is a terminal; a no-op otherwise.
class EchoOff
{
public:
    explicit EchoOff(std::FILE* in) : fd(::fileno(in))
    {
        if (!::isatty(fd) || ::tcgetattr(fd, &saved) != 0)
            return;
        auto quiet = saved;
        quiet.c_lflag &= static_cast<tcflag_t>(~ECHO);
        active = ::tcsetattr(fd, TCSAFLUSH, &quiet) == 0;
    }

    ~EchoOff()
    {
        if (active)
            ::tcsetattr(fd, TCSAFLUSH, &saved);
    }

    bool isActive() const { return active; }

    EchoOff(const EchoOff&) = delete;
    EchoOff& operator=(const EchoOff&) = delete;

private:
    int fd;
    termios saved {};
    bool active = false;
};

juce::String readHiddenLine(std::FILE* in, std::FILE* out, const char* prompt)
{
    std::fputs(prompt, out);
    std::fflush(out);

    const EchoOff echoOff(in);
    std::string line;
    int c;
    while ((c = std::fgetc(in)) != EOF && c != '\n')
        line.push_back(static_cast<char>(c));

    if (echoOff.isActive())
        std::fputc('\n', out);
    return cleanTokenValue(juce::String::fromUTF8(line.c_str()));
}
}

int runTokenSet(std::FILE* in, std::FILE* out, const juce::File& home)
{
    const auto id = readHiddenLine(in, out, "Modal token id: ");
    const auto secret = readHiddenLine(in, out, "Modal token secret: ");
    if (id.isEmpty() || secret.isEmpty())
    {
        std::fprintf(out, "a3tunes token set: the %s is empty; nothing saved\n", id.isEmpty() ? "id" : "secret");
        return exitFailure;
    }

    juce::String problem;
    if (!saveToken(home, { id, secret }, problem))
    {
        std::fprintf(out, "a3tunes token set: %s\n", problem.toRawUTF8());
        return exitFailure;
    }
    std::fprintf(out, "saved to %s\n", tokenFile(home).getFullPathName().toRawUTF8());
    return exitOk;
}

int runTokenCheck(const juce::StringPairArray& environment, const juce::File& home, std::FILE* out)
{
    juce::String problem;
    if (readToken(environment, home, problem))
    {
        std::fputs("Modal token: present\n", out);
        return exitOk;
    }
    std::fprintf(out, "Modal token: absent (%s)\n", problem.toRawUTF8());
    return exitFailure;
}

juce::StringPairArray processEnvironment()
{
    juce::StringPairArray env(false);
    for (char** entry = environ; entry != nullptr && *entry != nullptr; ++entry)
    {
        const juce::String pair = juce::String::fromUTF8(*entry);
        const auto equals = pair.indexOfChar('=');
        if (equals > 0)
            env.set(pair.substring(0, equals), pair.substring(equals + 1));
    }
    return env;
}

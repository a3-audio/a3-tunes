// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "TokenCommand.h"

#include "ModalToken.h"
#include "SeparationToken.h"

#include <csignal>
#include <string>
#include <termios.h>
#include <unistd.h>

extern char** environ;

namespace
{
constexpr int exitOk = 0;
constexpr int exitFailure = 2;

// What the signal handler needs to give the terminal its echo back (only one EchoOff at a time).
int echoFd = -1;
termios echoSaved {};
struct sigaction beforeInt {}, beforeTerm {};

// Ctrl-C or SIGTERM while echo is off: restore the terminal, put the earlier handling back and
// send the signal on to it (blocked while this runs, so it is delivered on return).
extern "C" void restoreEchoAndPassOn(int signal)
{
    ::tcsetattr(echoFd, TCSANOW, &echoSaved);
    ::sigaction(signal, signal == SIGINT ? &beforeInt : &beforeTerm, nullptr);
    ::raise(signal);
}

// Turns terminal echo off for its lifetime when `in` is a terminal; a no-op otherwise. A signal
// that ends the program meanwhile still finds the echo restored.
class EchoOff
{
public:
    explicit EchoOff(std::FILE* in) : fd(::fileno(in))
    {
        if (!::isatty(fd) || ::tcgetattr(fd, &saved) != 0)
            return;
        echoFd = fd;
        echoSaved = saved;
        struct sigaction restore {};
        restore.sa_handler = restoreEchoAndPassOn;
        sigemptyset(&restore.sa_mask);
        ::sigaction(SIGINT, &restore, &beforeInt);
        ::sigaction(SIGTERM, &restore, &beforeTerm);

        auto quiet = saved;
        quiet.c_lflag &= static_cast<tcflag_t>(~ECHO);
        active = ::tcsetattr(fd, TCSANOW, &quiet) == 0;
        if (!active)
            restoreHandlers();
    }

    ~EchoOff()
    {
        if (!active)
            return;
        ::tcsetattr(fd, TCSANOW, &saved);
        restoreHandlers();
    }

    bool isActive() const { return active; }

    EchoOff(const EchoOff&) = delete;
    EchoOff& operator=(const EchoOff&) = delete;

private:
    // The handlers as they were, unless the signal handler already put one back itself.
    static void restoreHandlers()
    {
        struct sigaction current {};
        ::sigaction(SIGINT, nullptr, &current);
        if (current.sa_handler == restoreEchoAndPassOn)
            ::sigaction(SIGINT, &beforeInt, nullptr);
        ::sigaction(SIGTERM, nullptr, &current);
        if (current.sa_handler == restoreEchoAndPassOn)
            ::sigaction(SIGTERM, &beforeTerm, nullptr);
    }

    int fd;
    termios saved {};
    bool active = false;
};

juce::String readLine(std::FILE* in, std::FILE* out, bool echoIsOff, const char* prompt)
{
    std::fputs(prompt, out);
    std::fflush(out);

    std::string line;
    int c;
    while ((c = std::fgetc(in)) != EOF && c != '\n')
        line.push_back(static_cast<char>(c));

    if (echoIsOff)
        std::fputc('\n', out);
    return cleanTokenValue(juce::String::fromUTF8(line.c_str()));
}
}

int runModalTokenSet(std::FILE* in, std::FILE* out, const juce::File& home)
{
    // One switch for both reads, applied without flushing: a pasted "id<newline>secret<newline>"
    // is already queued on the terminal and must survive it.
    juce::String id, secret;
    {
        const EchoOff echoOff(in);
        id = readLine(in, out, echoOff.isActive(), "Modal token id: ");
        secret = readLine(in, out, echoOff.isActive(), "Modal token secret: ");
    }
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

int runModalTokenCheck(const juce::StringPairArray& environment, const juce::File& home, std::FILE* out)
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

int runTokenSet(std::FILE* in, std::FILE* out, const juce::File& home)
{
    juce::String value;
    {
        const EchoOff echoOff(in);
        value = readLine(in, out, echoOff.isActive(), "Separation server token: ");
    }
    if (value.isEmpty())
    {
        std::fputs("a3tunes token set: the token is empty; nothing saved\n", out);
        return exitFailure;
    }

    juce::String problem;
    if (!saveSeparationToken(home, {value}, problem))
    {
        std::fprintf(out, "a3tunes token set: %s\n", problem.toRawUTF8());
        return exitFailure;
    }
    std::fprintf(out, "saved to %s\n", separationTokenFile(home).getFullPathName().toRawUTF8());
    return exitOk;
}

int runTokenCheck(const juce::StringPairArray& environment, const juce::File& home, std::FILE* out)
{
    juce::String problem;
    const auto source = separationTokenSource(environment, home, problem);
    std::fprintf(out, "separation token: %s\n", describeSeparationTokenSource(source, problem).toRawUTF8());
    return source == SeparationTokenSource::missing ? exitFailure : exitOk;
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

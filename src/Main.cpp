// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "Options.h"

#include <cstdio>

namespace
{
constexpr int exitOk = 0;
constexpr int exitFailure = 2;

const char* usage =
    "usage: a3tunes <command> [options]\n"
    "\n"
    "commands:\n"
    "  prepare <audio> --out <dir> [--models <set>] [--dry-run] [--force] [--tools-dir <dir>]\n"
    "  setup\n"
    "  token\n"
    "\n"
    "  a3tunes --help    show this text\n";

int printUsage(std::FILE* stream, int code)
{
    std::fputs(usage, stream);
    return code;
}

int notImplemented(const char* command)
{
    std::fprintf(stderr, "a3tunes %s: not implemented yet\n", command);
    return exitFailure;
}

int runPrepare(const juce::StringArray& args)
{
    juce::String error;
    const auto options = parsePrepare(args, error);
    if (!options)
    {
        std::fprintf(stderr, "a3tunes prepare: %s\n", error.toRawUTF8());
        return exitFailure;
    }
    return notImplemented("prepare");
}
}

int main(int argc, char** argv)
{
    juce::StringArray args;
    for (int i = 1; i < argc; ++i)
        args.add(argv[i]);

    if (args.isEmpty())
        return printUsage(stderr, exitFailure);

    const auto command = args[0];
    args.remove(0);

    if (command == "--help" || command == "-h")
        return printUsage(stdout, exitOk);
    if (command == "prepare")
        return runPrepare(args);
    if (command == "setup" || command == "token")
        return notImplemented(command.toRawUTF8());

    std::fprintf(stderr, "a3tunes: unknown command %s\n", command.toRawUTF8());
    return printUsage(stderr, exitFailure);
}

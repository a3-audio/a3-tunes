// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "AddSections.h"
#include "AddWaveform.h"
#include "AnalyzeCommand.h"
#include "CurlHttpTransport.h"
#include "DiscogsToken.h"
#include "EnrichLibrary.h"
#include "EventsBatch.h"
#include "EventsStats.h"
#include "FoldSidecar.h"
#include "Options.h"
#include "Prepare.h"
#include "Rephase.h"
#include "Separator.h"
#include "ServerCommand.h"
#include "TokenCommand.h"
#include "ToolRunner.h"

#include <cstdio>
#include <iostream>

namespace
{
constexpr int exitOk = 0;
constexpr int exitFailure = 2;

const char* usage =
    "usage: a3tunes <command> [options]\n"
    "\n"
    "commands:\n"
    "  prepare <audio> --out <dir> [--models <set>] [--endpoint <url>] [--dry-run] [--force] [--no-enrich] [--no-key]\n"
    "                  one upload to the separation server: as soon as its grid is in, write <dir>/<audio>.a3mkv\n"
    "                  with the original, the grid and hot cues, its musical key (found from the original while the\n"
    "                  server works, when this build has libKeyFinder and the set has none; --no-key skips it), and\n"
    "                  fill the empty fields and Discogs tags from MusicBrainz and Discogs (--no-enrich skips that;\n"
    "                  neither ever fails the run); then add the four stems and the 3D events (rules v5) from the\n"
    "                  same job; exit 4: the set is written, its stems are missing (run the same command again to\n"
    "                  add them); exit 3: stems in, 3D events not made\n"
    "  prepare <audio> --out <dir> --separator-tool [--tools-dir <dir>] [--no-analyze] [...]\n"
    "                  separate with the stemseparator program on your Modal account instead; --no-analyze\n"
    "                  stops at the written set\n"
    "  add-waveform <file-or-dir> [--dry-run] [--columns-per-second N]\n"
    "                  store the waveform in .a3mkv files that lack one (rewrites each file)\n"
    "  add-sections <file-or-dir> [--dry-run]\n"
    "                  compute the section features of .a3mkv files from their stems and the grid they store\n"
    "  rephase <file-or-dir> [--write]\n"
    "                  move a stored grid's bar 1 onto a downbeat just before the start (analysed before\n"
    "                  that counted); only the grid's first beat changes; without --write it only says what\n"
    "                  it would move\n"
    "  analyze <file-or-dir> [--force]\n"
    "                  analyse beats and events (build-up, roll, drop, breakdown) of .a3mkv files on the\n"
    "                  separation server, from their four stems as one 8-channel upload (no new separation;\n"
    "                  a file of the original alone sends the original); stored in each file. Files\n"
    "                  already analysed are not analysed again unless --force; every set also gets the\n"
    "                  3D-events check: a set with stems and a grid but no events gets them, a set with\n"
    "                  events is left untouched\n"
    "  enrich <file-or-dir> [--apply] [--min-score N]\n"
    "                  fill the empty genre, label and year of .a3mkv files from Discogs (a release of the same\n"
    "                  artist); never replaces a value; without --apply it only says what it would write\n"
    "  events <library> [--replace] [--dry-run] [--rules v1|v2|v3|v4|v5] [--only <set>] [--cache <analysis.xml>]\n"
    "                  prepare the events of every set in a library, one set at a time; hand events are\n"
    "                  kept; an .a3mkv's go into the file, or into the rig's sidecar when one is beside it;\n"
    "                  a set open on a deck without one, or loose stems without the rig's events file, are\n"
    "                  skipped: nothing but music is made in the library\n"
    "                  v4 (v3 plus the roll finder) places roll shots too; v5 is v4 plus the build-ups, rolls\n"
    "                  and drops of 'a3tunes analyze' (v4 where a file has none); v3 is the default\n"
    "  events-stats <file-or-dir>...\n"
    "                  count the shots of .a3mkv files by origin, shape and stem: how many carry a thumbs-up\n"
    "                  (marked good in the editor); no thumbs-up means not rated, not bad; writes nothing\n"
    "  fold <file-or-dir>... [--dry-run]\n"
    "                  fold the rig's sidecar (<set>.a3events.json) of .a3mkv files into the file, as the FOLD\n"
    "                  button does: checked, read back, then the sidecar is moved out of the library to\n"
    "                  <cache>/folded/<key>-<name>.folded-<date>-<time>, <cache> ~/.cache/a3 by default\n"
    "                  (nothing is deleted); a set\n"
    "                  without a sidecar is skipped, one Tunes does not touch is\n"
    "                  refused with the reason; --dry-run writes nothing; exit 2 only when a set failed.\n"
    "                  First a levels file an earlier run left beside a set (<set>.a3analysis.json) goes into the\n"
    "                  file the same way, then it is moved to the same folder as <name>.a3analysis.json.folded-...; one\n"
    "                  written for an earlier state of the file (another key) is reported and left\n"
    "  server set <url>  store the separation server's address (https://...)\n"
    "  server check    ask the separation server what it serves\n"
    "  token set       store the separation server's token (typed, never echoed)\n"
    "  token check     report where the separation token is found\n"
    "  token set --modal | token check --modal\n"
    "                  the Modal token id and secret, for setup and --separator-tool\n"
    "  setup --separator <checkout> [--venv <dir>] [--tools-dir <dir>]\n"
    "                  install the stem separator and deploy it to your Modal account\n"
    "\n"
    "  a3tunes --help    show this text\n";

int printUsage(std::FILE* stream, int code)
{
    std::fputs(usage, stream);
    return code;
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
    installInterruptHandlers();
    ProcessToolRunner runner;
    return prepare(*options, processPrepareEnvironment(), runner, std::cout, std::cerr);
}

// --tools-dir, PATH, /usr/lib/a3tunes, /usr/lib/stemdeck, then (dev builds only) this source tree's tools/.
std::optional<juce::File> findSetupScript(const juce::File& toolsDir)
{
    const juce::String name = "setup-separator-venv.sh";
    if (auto found = findTool(name, toolsDir))
        return found;
#ifdef A3TUNES_SOURCE_TOOLS_DIR
    auto inSourceTree = juce::File(A3TUNES_SOURCE_TOOLS_DIR).getChildFile(name);
    if (inSourceTree.existsAsFile())
        return inSourceTree;
#endif
    return std::nullopt;
}

int runSetup(const juce::StringArray& args)
{
    juce::String error;
    const auto options = parseSetup(args, error);
    if (!options)
    {
        std::fprintf(stderr, "a3tunes setup: %s\n", error.toRawUTF8());
        return exitFailure;
    }

    const auto home = juce::File::getSpecialLocation(juce::File::userHomeDirectory);
    const auto token = readToken(processEnvironment(), home, error);
    if (!token)
    {
        std::fprintf(stderr, "a3tunes setup: %s\n", error.toRawUTF8());
        return exitFailure;
    }
    const auto script = findSetupScript(options->toolsDir);
    if (!script)
    {
        std::fputs("a3tunes setup: setup-separator-venv.sh not found; point at it with --tools-dir\n", stderr);
        return exitFailure;
    }

    SetupJob job;
    job.checkout = options->checkout;
    job.venv = options->venv != juce::File() ? options->venv : defaultSeparatorVenv(home);
    job.script = *script;
    std::printf("installing the separator into %s, then deploying it to Modal\n",
                job.venv.getFullPathName().toRawUTF8());
    ProcessToolRunner runner;
    if (!setupSeparator(job, *token, runner, error))
    {
        std::fprintf(stderr, "a3tunes setup: %s\n", error.toRawUTF8());
        return exitFailure;
    }
    std::printf("separator ready: %s\n", separatorExecutable(job.venv).getFullPathName().toRawUTF8());
    return exitOk;
}

int runAddWaveform(const juce::StringArray& args)
{
    juce::String error;
    const auto options = parseAddWaveform(args, error);
    if (!options)
    {
        std::fprintf(stderr, "a3tunes add-waveform: %s\n", error.toRawUTF8());
        return exitFailure;
    }
    installInterruptHandlers();
    return addWaveform(*options, interruptRequested, std::cout, std::cerr);
}

int runAddSections(const juce::StringArray& args)
{
    juce::String error;
    const auto options = parseAddSections(args, error);
    if (!options)
    {
        std::fprintf(stderr, "a3tunes add-sections: %s\n", error.toRawUTF8());
        return exitFailure;
    }
    installInterruptHandlers();
    return addSections(*options, interruptRequested, std::cout, std::cerr);
}

int runRephase(const juce::StringArray& args)
{
    juce::String error;
    const auto options = parseRephase(args, error);
    if (!options)
    {
        std::fprintf(stderr, "a3tunes rephase: %s\n", error.toRawUTF8());
        return exitFailure;
    }
    installInterruptHandlers();
    return rephase(*options, interruptRequested, std::cout, std::cerr);
}

int runEnrich(const juce::StringArray& args)
{
    juce::String error;
    const auto options = parseEnrich(args, error);
    if (!options)
    {
        std::fprintf(stderr, "a3tunes enrich: %s\n", error.toRawUTF8());
        return exitFailure;
    }
    juce::StringPairArray environment;
    for (const auto* name : {"DISCOGS_TOKEN"})
        if (const auto* value = std::getenv(name))
            environment.set(name, value);
    juce::String problem;
    const auto token = discogs::readToken(environment, juce::File::getSpecialLocation(juce::File::userHomeDirectory), problem);
    if (!token)
    {
        std::fprintf(stderr, "a3tunes enrich: no Discogs token (%s)\n", problem.toRawUTF8());
        return exitFailure;
    }
    installInterruptHandlers();
    CurlTransportSettings settings;
    settings.connectTimeoutMs = 10000;
    settings.requestTimeoutMs = 20000;
    CurlHttpTransport web(settings);
    return enrichLibrary(*options, *token, web, enrichment::sleepingWaiter(), interruptRequested, std::cout, std::cerr);
}

int runEvents(const juce::StringArray& args)
{
    juce::String error;
    const auto options = parseEvents(args, error);
    if (!options)
    {
        std::fprintf(stderr, "a3tunes events: %s\n", error.toRawUTF8());
        return exitFailure;
    }
    installInterruptHandlers();
    return prepareLibraryEvents(*options, interruptRequested, std::cout, std::cerr);
}

int runEventsStats(const juce::StringArray& args)
{
    return eventsstats::run(args, std::cout, std::cerr);
}

int runFold(const juce::StringArray& args)
{
    return fold::run(args, std::cout, std::cerr);
}

int runToken(const juce::StringArray& args)
{
    const auto home = juce::File::getSpecialLocation(juce::File::userHomeDirectory);
    const bool modal = args.size() == 2 && args[1] == "--modal";
    if (args.size() == 1 || modal)
    {
        if (args[0] == "set")
            return modal ? runModalTokenSet(stdin, stderr, home) : runTokenSet(stdin, stderr, home);
        if (args[0] == "check")
            return modal ? runModalTokenCheck(processEnvironment(), home, stdout)
                         : runTokenCheck(processEnvironment(), home, stdout);
    }
    std::fputs("usage: a3tunes token set | a3tunes token check   (--modal: the Modal token)\n", stderr);
    return exitFailure;
}

int runAnalyze(const juce::StringArray& args)
{
    juce::String error;
    const auto options = parseAnalyze(args, error);
    if (!options)
    {
        std::fprintf(stderr, "a3tunes analyze: %s\n", error.toRawUTF8());
        return exitFailure;
    }
    installInterruptHandlers();
    const auto environment = processPrepareEnvironment();
    return analyzeLibrary(*options, environment.variables, environment.home, makeHttpSeparationClient, interruptRequested,
                          std::cout, std::cerr);
}

int runServer(const juce::StringArray& args)
{
    const auto environment = processPrepareEnvironment();
    if (!args.isEmpty() && args[0] == "set")
        return runServerSet(juce::StringArray(args.begin() + 1, args.size() - 1), environment.home, std::cout, std::cerr);
    if (args.size() == 1 && args[0] == "check")
        return runServerCheck(environment.variables, environment.home, makeHttpSeparationClient, std::cout, std::cerr);
    std::fputs("usage: a3tunes server set <url> | a3tunes server check\n", stderr);
    return exitFailure;
}
}

int main(int argc, char** argv)
{
    auto args = commandLineArguments(argc, argv);

    if (args.isEmpty())
        return printUsage(stderr, exitFailure);

    const auto command = args[0];
    args.remove(0);

    if (command == "--help" || command == "-h")
        return printUsage(stdout, exitOk);
    if (command == "prepare")
        return runPrepare(args);
    if (command == "token")
        return runToken(args);
    if (command == "server")
        return runServer(args);
    if (command == "add-waveform")
        return runAddWaveform(args);
    if (command == "add-sections")
        return runAddSections(args);
    if (command == "rephase")
        return runRephase(args);
    if (command == "enrich")
        return runEnrich(args);
    if (command == "analyze")
        return runAnalyze(args);
    if (command == "events")
        return runEvents(args);
    if (command == "events-stats")
        return runEventsStats(args);
    if (command == "fold")
        return runFold(args);
    if (command == "setup")
        return runSetup(args);

    std::fprintf(stderr, "a3tunes: unknown command %s\n", command.toRawUTF8());
    return printUsage(stderr, exitFailure);
}

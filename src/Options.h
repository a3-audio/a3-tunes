// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <juce_core/juce_core.h>

#include "EventRules/Rules.h"

#include <optional>

// The words after the program name, as UTF-8 text: a path with an umlaut stays that path (a plain `StringArray::add(char*)`
// reads the bytes as Latin-1 and the file is then "neither a file nor a folder").
juce::StringArray commandLineArguments(int argc, const char* const* argv);

struct PrepareOptions
{
    juce::File input;
    juce::File out;
    juce::String models = "space4";
    bool dryRun = false;
    bool force = false;
    juce::String endpoint; // --endpoint: the separation server for this run, as typed; empty = the stored one
    // --separator-tool: the stemseparator program on the user's Modal account instead of the
    // server, as prepare separated before the server existed (13.6i removes it).
    bool separatorTool = false;
    juce::File toolsDir; // where --separator-tool looks first
    // --separator-tool only: after the write, the ANALYZE chain on the written set (analyzefinish::analyzeAndFinish).
    // --no-analyze stops at the written set. The server path's one upload brings its analysis in the same job.
    bool analyze = true;
    // The chain's last step (EnrichSet.h): the metadata and the Discogs tags. --no-enrich skips it.
    bool enrich = true;
    // The key step (AnalyzeKey.h): the musical key from the original, written when the set has none. --no-key skips it.
    bool key = true;
};

// Arguments after the "prepare" word. On failure returns nullopt and sets `error`.
std::optional<PrepareOptions> parsePrepare(const juce::StringArray& args, juce::String& error);

struct SetupOptions
{
    juce::File checkout; // the a3-stem-separator checkout (--separator)
    juce::File venv;     // empty: the default place
    juce::File toolsDir;
};

// Arguments after the "setup" word. On failure returns nullopt and sets `error`.
std::optional<SetupOptions> parseSetup(const juce::StringArray& args, juce::String& error);

struct AddWaveformOptions
{
    juce::File target; // one .a3mkv, or a directory scanned recursively
    bool dryRun = false;
    int columnsPerSecond = 150; // WaveformPeaks.h defaultColumnsPerSecond
};

// Arguments after the "add-waveform" word. On failure returns nullopt and sets `error`.
std::optional<AddWaveformOptions> parseAddWaveform(const juce::StringArray& args, juce::String& error);

struct AddSectionsOptions
{
    juce::File target; // one .a3mkv, or a directory scanned recursively
    bool dryRun = false;
};

// Arguments after the "add-sections" word. On failure returns nullopt and sets `error`.
std::optional<AddSectionsOptions> parseAddSections(const juce::StringArray& args, juce::String& error);

struct RephaseOptions
{
    juce::File target; // one .a3mkv, or a directory scanned recursively
    bool write = false; // without it a dry run
};

// Arguments after the "rephase" word. On failure returns nullopt and sets `error`.
std::optional<RephaseOptions> parseRephase(const juce::StringArray& args, juce::String& error);

struct AnalyzeOptions
{
    juce::File target; // one .a3mkv, or a directory scanned recursively
    bool force = false; // --force: analyse files that already hold an analysis again
    juce::String endpoint; // the server for this run, as typed; empty = the stored one (prepare's --endpoint)
    bool checkEvents = true; // every analysed or skipped file gets analyzefinish::checkEvents (off in that chain itself)
};

// Arguments after the "analyze" word. On failure returns nullopt and sets `error`.
std::optional<AnalyzeOptions> parseAnalyze(const juce::StringArray& args, juce::String& error);

struct EnrichOptions
{
    juce::File target; // one .a3mkv, or a directory scanned recursively
    bool apply = false; // without it the command only says what it would write
    double minScore = 0.85;
};

// Arguments after the "enrich" word. On failure returns nullopt and sets `error`.
std::optional<EnrichOptions> parseEnrich(const juce::StringArray& args, juce::String& error);

struct EventsOptions
{
    juce::File library;                                    // a folder, scanned recursively
    bool replace = false;                                  // --replace: redo the prepared events, keep the hand ones
    bool dryRun = false;                                   // --dry-run: write nothing, not even the levels
    eventrules::RuleSet rules = eventrules::RuleSet::v3;   // --rules v1|v2|v3|v4|v5
    bool analysisRules = false;                            // --rules v5: v4, then the stored analysis (EventRulesV5.h)
    juce::String only;                                     // --only <set>: that set alone
    juce::File cache;                                      // --cache: StemDeck's analysis.xml, the loose sets' grids
};

// StemDeck's analysis cache, where the loose sets' grids are: ~/.config/StemDeck/analysis.xml.
juce::File defaultAnalysisCache();

// Arguments after the "events" word. On failure returns nullopt and sets `error`.
std::optional<EventsOptions> parseEvents(const juce::StringArray& args, juce::String& error);

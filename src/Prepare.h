// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "AnalyzeKey.h"
#include "EnrichSet.h"
#include "OneUpload.h"
#include "Options.h"
#include "SeparationServer.h"
#include "ToolRunner.h"

#include <functional>
#include <ostream>

// How a failed prepare ended, for a caller that is not a terminal (the GUI's separation job).
struct PrepareFailure
{
    juce::String message;     // what `err` got after "a3tunes prepare: "; never the token
    juce::String serviceCode; // the separation server's or client's error code; empty for a local refusal
    bool stopped = false;     // the stop (Ctrl-C or shouldStop) ended it
    juce::File keptStems;     // the folder the paid stems were kept in; none when nothing was paid for
    juce::File setWithoutStems; // the one upload's stage 1 set, there without its stems (prepareStemsMissing)
};

// Where prepare finds the server, the token and the separator; the process's own in the program,
// a test's own in the tests.
// Seams for the tests and the GUI: empty members mean the real behaviour.
struct PrepareSeams
{
    std::function<bool(const juce::File& from, const juce::File& to)> moveFile; // default moveStem
    // Called as each stage starts. On the server: the job's upload, queued, running, grid, then stage 1's write and
    // enrich, then download, stems and events (stage 2), and keep after a failure. With --separator-tool:
    // analysis, waveform, write, analyze and finish (the ANALYZE chain).
    std::function<void(const juce::String& stage)> onStage;
    // Stage 1's set, written to <out>/<name>.a3mkv, put where it goes (the GUI: into the library, at once). Returns
    // where it is now, or nullopt and why not. Empty: it stays where it was written.
    std::function<std::optional<juce::File>(const juce::File& written, juce::String& problem)> placeSet;
    // How stage 2 puts the stems into the set; empty: a3t::addStems.
    oneupload::StemAdder addStems;
    // The enrich step's place as a whole (the GUI's vocabulary and transports); empty: from the options and home.
    std::optional<enrichset::Place> enrich;
    // What stage 1's enrich step did, once it ran (the GUI's report: no token, or why not enriched).
    std::function<void(const enrichset::Enriched&)> onEnriched;
    // The key step's place (the GUI's, a test's detector); empty: libKeyFinder where the build has it. --no-key wins.
    std::optional<analyzekey::Place> key;
    SeparationClientFactory makeClient; // default makeHttpSeparationClient
    // Asked wherever prepare looks for Ctrl-C; default interruptRequested. The GUI's Cancel.
    std::function<bool()> shouldStop;
    // Called once when prepare fails, before it returns 2.
    std::function<void(const PrepareFailure&)> onFailure;
    // How the chain's enrich step reaches MusicBrainz and Discogs, and how it waits; default libcurl and sleeping.
    enrichset::TransportFactory makeLookupTransport;
    enrichment::Waiter lookupWait;
};

struct PrepareEnvironment
{
    juce::StringPairArray variables; // read for A3SEP_TOKEN (and MODAL_TOKEN_* with --separator-tool)
    juce::File home;                 // ~/.config/a3-tunes (server, tokens), the separator venv,
                                     // kept stems; empty when HOME is unset or not absolute
    juce::File tempRoot;             // where the work dir is made
    PrepareSeams seams;
};

PrepareEnvironment processPrepareEnvironment();

// prepare's exit when the set was written with its stems but what follows did not finish (the ANALYZE chain with
// --separator-tool; the waveform, final analysis or 3D events of the one upload): the set (and its paid stems)
// stays; `a3tunes analyze <set>` does the rest.
constexpr int prepareNotAnalysed = 3;
// The one upload's set is written (original, grid, hot cues) but its stems are missing: the job or adding them
// failed. Running prepare on the same input and --out again adds them to it (its changes stay).
constexpr int prepareStemsMissing = 4;

// The separator refuses longer tracks without --long; prepare refuses them before any upload.
constexpr double longestTrackSeconds = 20 * 60;

// `a3tunes prepare`: <out>/<input name>.a3mkv from one track. Order: an existing output without
// --force stops it (unless it holds the original only: a set of the one upload whose stems are missing, which gets
// them now); the input is checked; a dry run prints the offline cost line and ends there (no server, no token, no
// tool). Then the server and its token are read, the server is asked what it serves (API 1.2), and the licence and
// cost lines are printed, all before the paid upload. Then the one upload (the server's prepare job): as soon as the
// server has the grid, stage 1 writes the set with the original alone, the grid, the stored analysis and the hot
// cues, places it (seams.placeSet), writes its musical key (found from the input beside the job, never over a key the
// set holds, never failing the run) and enriches it; when the job is done, stage 2 adds the four stems to that file,
// with sections, the five-track waveform, the final analysis and the 3D events by rules v5 (OneUpload.h).
// Ctrl-C (interruptRequested) stops the job and deletes it on the server.
// With --separator-tool the stemseparator program and the Modal token replace the server, as before: separation,
// local analysis, the five-track write, then the ANALYZE chain (options.analyze), 3 when that fails.
// Progress goes to `out`, errors to `err`; neither ever carries a token. 0 on success; prepareStemsMissing when
// stage 1's set is there without stems; prepareNotAnalysed when the stems are in but what follows failed; 2 on any
// other failure, which leaves nothing behind but stems already paid for.
int prepare(const PrepareOptions& options, const PrepareEnvironment& environment, ToolRunner& runner,
            std::ostream& out, std::ostream& err);

// A fresh work dir below `tempRoot`: a3tunes-XXXXXX made by mkdtemp, so its name cannot be
// guessed or taken over beforehand and only the owner can enter it. nullopt if it cannot be made.
std::optional<juce::File> makeWorkDir(const juce::File& tempRoot);

// Moves a file without ever losing it: a rename, or, across file systems, a copy that is synced
// and checked for its size before the source is removed. false leaves the source in place.
bool moveStem(const juce::File& from, const juce::File& to);

// At most `maxBytes` bytes of UTF-8, cut on a character boundary.
juce::String truncateUtf8(const juce::String& text, int maxBytes);

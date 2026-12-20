// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "EnrichSet.h"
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
};

// Where prepare finds the server, the token and the separator; the process's own in the program,
// a test's own in the tests.
// Seams for the tests and the GUI: empty members mean the real behaviour.
struct PrepareSeams
{
    std::function<bool(const juce::File& from, const juce::File& to)> moveFile; // default moveStem
    // Called as each stage starts: the separation's upload, queued, running and download (on the
    // server), then analysis, waveform, write, analyze and finish (the ANALYZE chain), and keep after a failure.
    std::function<void(const juce::String& stage)> onStage;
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

// prepare's exit when the set was written but the ANALYZE chain after it did not finish: the set (and its paid
// stems) stays; `a3tunes analyze <set>` does the rest.
constexpr int prepareNotAnalysed = 3;

// The separator refuses longer tracks without --long; prepare refuses them before any upload.
constexpr double longestTrackSeconds = 20 * 60;

// `a3tunes prepare`: <out>/<input name>.a3mkv from one track. Order: an existing output without
// --force stops it; the input is checked; a dry run prints the offline cost line and ends there
// (no server, no token, no tool). Then the server and its token are read, the server is asked what
// it serves, and the licence and cost lines are printed, all before the paid upload; then
// separation, the local analysis (grid, sections), waveform and the write, which verifies the file before it
// takes the output's name; then, unless options.analyze is off, the ANALYZE chain on the written set (the
// server's analysis, 3D events by rules v5, hot cues: analyzefinish::analyzeAndFinish), 3 when it fails. Ctrl-C (interruptRequested) stops the separation and deletes the server's job.
// With --separator-tool the stemseparator program and the Modal token replace the server, as
// before. Progress goes to `out`, errors to `err`; neither ever carries a token. 0 on success, 2
// on any failure, which leaves nothing behind but stems already paid for.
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

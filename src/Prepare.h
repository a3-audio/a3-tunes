// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "Options.h"
#include "ToolRunner.h"

#include <functional>
#include <ostream>

// Where prepare finds the token and the separator; the process's own in the program, a test's
// own in the tests.
// Seams for the tests: empty members mean the real behaviour.
struct PrepareSeams
{
    std::function<bool(const juce::File& from, const juce::File& to)> moveFile; // default moveStem
    std::function<void(const juce::String& stage)> onStage; // called as each stage after the separation starts
};

struct PrepareEnvironment
{
    juce::StringPairArray variables; // read for MODAL_TOKEN_ID / MODAL_TOKEN_SECRET
    juce::File home;                 // ~/.config/a3-tunes/modal.token, ~/.modal.toml, the separator venv,
                                     // kept stems; empty when HOME is unset or not absolute
    juce::File tempRoot;             // where the work dir is made
    PrepareSeams seams;
};

PrepareEnvironment processPrepareEnvironment();

// The separator refuses longer tracks without --long; prepare refuses them before any upload.
constexpr double longestTrackSeconds = 20 * 60;

// `a3tunes prepare`: <out>/<input name>.a3mkv from one track. Order: an existing output without
// --force stops it; the input is checked and the cost line printed; a dry run ends there (no
// token, no tool). Then the tools are found and the token read, all before the paid separation;
// then separation, analysis, waveform, events and the write, which verifies the file before it
// takes the output's name. Progress goes to `out`, errors to `err`; neither ever carries the
// token. 0 on success, 2 on any failure, which leaves nothing behind.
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

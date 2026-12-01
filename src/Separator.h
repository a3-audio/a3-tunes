// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "ModalToken.h"
#include "ToolRunner.h"

#include <array>
#include <optional>

// ---- cost -----------------------------------------------------------------------------------
// Mirrors a3-stem-separator's cost.py: GPU seconds = audio seconds x 0.3 x checkpoint runs of
// the model set, priced at Modal's A10 rate. A rough guess, printed before any upload.

struct Cost
{
    double audioSeconds = 0;
    juce::String modelSet;
    int checkpointRuns = 0;
    double gpuSeconds = 0;
    double usd = 0;
};

// Checkpoint runs of a model set (registry.py); nullopt for a set the separator does not know.
std::optional<int> checkpointRunsFor(const juce::String& modelSet);

// The model sets the separator knows, the default (space4) first.
juce::StringArray modelSetNames();

// The estimate for `audioSeconds` of audio with a set; nullopt for a set the separator does not know.
std::optional<Cost> costFor(double audioSeconds, const juce::String& modelSet);

// "sw4: about 18 GPU s and $0.006 per minute of audio, estimate" (from costFor(60, set)).
juce::String describeCostPerMinute(const Cost& perMinute);

// Reads only the file's header for its length. On failure returns nullopt and sets `problem`
// (names the file or the set).
std::optional<Cost> estimateCost(const juce::File& input, const juce::String& modelSet, juce::String& problem);

// "4.0 min of audio, set space4, about 216 GPU s, about $0.07, estimate"
juce::String describeCost(const Cost& cost);

// ---- separation -----------------------------------------------------------------------------

// Where the stems came from; Task 7 writes it into the container's stemSource field.
struct StemSourceInfo
{
    juce::String method = "a3-stem-separator";
    juce::String modelSet;
    juce::String separatorVersion; // from setup's record (readSeparatorVersion); separate leaves it empty
    juce::String createdAt;        // UTC, YYYY-MM-DDTHH:MM:SSZ
};

struct SeparationJob
{
    juce::File input;
    juce::File workDir;
    juce::String models = "space4";
    juce::File separator; // the stemseparator executable, normally <venv>/bin/stemseparator
};

struct SeparationResult
{
    bool ok = false;
    juce::String error; // never contains the token
    juce::String errorCode; // the separation service's code (SeparationService.h); empty from the child process
    std::array<juce::File, 4> stems; // stem 1..4, FLAC, directly in the work dir
    StemSourceInfo source;
};

// Runs the separator on the user's Modal account. The token reaches it only through the child's
// environment. On failure the work dir holds nothing this call wrote.
SeparationResult separate(const SeparationJob& job, const ModalToken& token, ToolRunner& runner);

juce::String utcTimestamp(juce::Time time);

// ---- setup ----------------------------------------------------------------------------------

struct SetupJob
{
    juce::File venv;     // created or updated
    juce::File checkout; // the a3-stem-separator checkout to install and deploy
    juce::File script;   // tools/setup-separator-venv.sh
};

// Runs the venv script (no token), then `<venv>/bin/modal deploy <checkout>/modal_app.py` with
// the token in its environment only, then records the checkout's version (separatorVersionFile). On failure sets `problem`, which never contains the token.
bool setupSeparator(const SetupJob& job, const ModalToken& token, ToolRunner& runner, juce::String& problem);

juce::File defaultSeparatorVenv(const juce::File& home);

// `git describe --always --dirty` of the checkout setup installed, recorded beside the venv by
// setupSeparator; empty when there is none.
juce::File separatorVersionFile(const juce::File& venv);
juce::String readSeparatorVersion(const juce::File& venv);
juce::File separatorExecutable(const juce::File& venv);

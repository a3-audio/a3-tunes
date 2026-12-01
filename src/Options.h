// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <juce_core/juce_core.h>

#include <optional>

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

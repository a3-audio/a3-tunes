// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <juce_core/juce_core.h>

#include <optional>

struct GuiOptions
{
    juce::File library;    // --library: the folder the window lists; empty: none yet
    juce::File open;       // --open: a track to show at start
    juce::File index;      // --index: the library index file; empty: defaultIndexFile()
    juce::File screenshot; // --screenshot: once the scan and the open are done, write the window's content as PNG here, then quit
    bool smoke = false;    // --smoke: open the window, paint once, quit with 0
};

// The arguments of a3tunes-gui. On failure returns nullopt and sets `error`.
std::optional<GuiOptions> parseGuiOptions(const juce::StringArray& args, juce::String& error);

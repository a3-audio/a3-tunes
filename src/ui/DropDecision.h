// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
// What the window does with files dropped on it, decided before anything opens: the first file
// that can open (a plain WAV, AIFF or FLAC, or an .a3mkv), the refusals with their reasons, and how
// many more could have opened. Only one opens: the editor shows one track, and the queue the
// maintainer asked for is a separation queue, which waits for the separation job (Plan 15.3).
#pragma once

#include "DroppedFile.h"

#include <juce_core/juce_core.h>

#include <optional>
#include <vector>

struct DropRefusal
{
    juce::File file;
    juce::String text; // one line, from the classifier
};

struct DropDecision
{
    std::optional<DroppedFile> open; // the first file that can open, in drop order
    bool alreadyOpen = false;        // `open` is the track shown now: nothing reloads
    std::vector<DropRefusal> refusals;
    int more = 0; // files after `open` that could have opened too; none of them opens

    // For the status line: the refusals and the files left out; empty when there is nothing to say.
    juce::String note() const;
};

// `shown` is the track the window shows now (or none).
DropDecision decideDrop(const std::vector<DroppedFile>& classified, const juce::File& shown);
// Classifies the paths (DroppedFile: reads headers, never writes), then decides.
DropDecision decideDrop(const juce::StringArray& paths, const juce::File& shown);

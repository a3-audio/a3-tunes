// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "Options.h"

#include <functional>
#include <iosfwd>

enum class SectionsOutcome
{
    added,       // sections.bin computed, stored and verified
    wouldAdd,    // --dry-run: computed, nothing written
    skipped,     // the file already has section features
    refused,     // not a file this command may touch (no stored grid, not five tracks, ...); unchanged
    failed,      // a refusal while writing; the file is unchanged
    interrupted  // SIGINT/SIGTERM; the file is unchanged
};

struct SectionsFileResult
{
    SectionsOutcome outcome = SectionsOutcome::refused;
    juce::String detail;
};

// Computes the file's sections.bin from its own four stems with the grid the file stores, and stores it. A file
// without a grid is refused: the grid is the DJ's or the analysis's decision, not something to guess here.
SectionsFileResult addSectionsToFile(const juce::File& file, bool dryRun, const std::function<bool()>& cancelled);

// The command: one line a file and a summary. 0 when every file was added, skipped or would be added.
int addSections(const AddSectionsOptions& options, const std::function<bool()>& cancelled, std::ostream& out,
                std::ostream& err);

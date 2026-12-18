// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "Options.h"

#include <functional>
#include <iosfwd>

// Grids analysed before a downbeat just before 0 s counted as the first bar's one: such a track starts on its
// one, a few ms early by the analysis, and its grid put bar 1 a whole bar later, so every bar count (phrases,
// rules, loops) was a bar late. The repair puts the stored first beat where the analysis would put it now
// (GridEdit::normalised): one bar earlier, the beats where they are. Only analysis.grid.firstBeat changes;
// events are stored in beats from it and move a bar with it, as on the GRID page's BAR keys.
enum class RephaseOutcome
{
    moved,      // the first beat written a bar earlier
    wouldMove,  // dry run: it would be
    unchanged,  // the first bar is right already
    skipped,    // corrected by hand: the DJ's grid is never touched
    refused,    // not a readable .a3mkv, or no grid
    failed      // a refusal while writing; the file is unchanged
};

struct RephaseFileResult
{
    RephaseOutcome outcome = RephaseOutcome::refused;
    double firstBeat = 0.0; // the first beat the file has (or would have) afterwards
    juce::String detail;
};

RephaseFileResult rephaseFile(const juce::File& file, bool write);

// The command: one line a file and a summary. 0 unless a file was refused or failed.
int rephase(const RephaseOptions& options, const std::function<bool()>& cancelled, std::ostream& out, std::ostream& err);

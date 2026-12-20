// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
// Hot cues from the server's analysis (AnalyzeResult.h): where ANALYZE puts cues on the pads A to H a
// set leaves free. Pure: no file, no window. The choice is made in suggest() alone; its comment says how.
#pragma once

#include "AnalyzeResult.h"
#include "TempoAnalysis.h"

#include <a3t/Attachments.h>
#include <a3t/Model.h>

#include <optional>
#include <vector>

namespace analyzecues
{
constexpr int pads = 8;             // hot cue slots 0..7, the pads A to H
constexpr double spreadBars = 8;    // two suggested cues lie at least this far apart
constexpr double duplicateBars = 4; // a suggestion this close to a cue the set holds would repeat it
constexpr double minConfidence = 0.5; // the contract's threshold, as rules v5 reads events

struct Context
{
    BeatGrid grid;          // the set's own grid: a cue lands on one of its bar lines
    int beatsPerBar = 4;
    double lengthSeconds = 0; // nothing at or after the track's end
    std::optional<double> firstSoundSeconds; // where the set's first sound starts (firstSoundSeconds), if known
};

// A column is audible when any track's peak in it reaches this (sample x 127: about -36 dBFS).
constexpr int audiblePeak = 2;

// Where the first column with an audible peak on any track starts, in seconds; none in a silent waveform.
std::optional<double> firstSoundSeconds(const a3t::Waveform&);

// The new hot cues for the pads `existing` leaves free (the first on the beat before the first sound, when known) (hot cues of slot 0..7 count as taken; every other
// cue is only kept clear of), sorted by time, in the free slots from the lowest up. Never more than the
// free pads; none without a grid. Each carries its role's colour (CueRoles.h) in its colour text.
std::vector<a3t::Cue> suggest(const analyze::Result&, const std::vector<a3t::Cue>& existing, const Context&);
} // namespace analyzecues

// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
// The server's analysis on the set's own grid. The server numbers its bars by its downbeats, and those are
// no regular bar grid (on the first real run many of its "bars" held one to three beats, so its bar 108 was
// the set's bar 64); only its times are musical. Everything Tunes builds from an analysis (rules v5, the hot
// cues) reads it through here, so no server bar number reaches a decision.
#pragma once

#include "AnalyzeResult.h"
#include "TempoAnalysis.h"

#include <optional>

namespace analyze
{
// The bar line of `grid` nearest to `seconds` (negative before the grid's first beat: the grid runs on
// backwards), or nullopt when that bar line lies before the track's start (0 s) or at or after `lengthBeats`
// (the track's end, in the grid's beats).
std::optional<int> barLineOnGrid(double seconds, const BeatGrid& grid, int beatsPerBar, double lengthBeats);

// `result` with every event's startBar/endBar and every cue's bar taken from its time on `grid` (the nearest
// bar line; an end past the track ends on the track's last bar line), and the server's numbers dropped.
// Events and cues whose start lies outside the track go; without a grid none is left.
Result onSetGrid(const Result& result, const BeatGrid& grid, int beatsPerBar, double lengthBeats);
} // namespace analyze

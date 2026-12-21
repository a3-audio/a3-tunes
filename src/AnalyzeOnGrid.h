// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
// The server's analysis on the set's own grid. The server numbers its bars by its downbeats, and those are
// no regular bar grid (on the first real run many of its "bars" held one to three beats, so its bar 108 was
// the set's bar 64); only its times are musical. Everything Tunes builds from an analysis (rules v5, the hot
// cues) reads it through here, so no server bar number reaches a decision.
#pragma once

#include "AnalyzeResult.h"
#include "TempoAnalysis.h"

#include <array>
#include <optional>
#include <vector>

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

// The set's own grid made from the server's beats (the one upload's stage 1, where no stems are there to find
// one): a constant tempo from the least-squares line through every beat (the server's bpm is the median of
// intervals on its frame grid, too coarse over minutes), its one on the first downbeat (the first beat without
// downbeats), moved by whole bars to the track's start as every grid edit leaves it (GridEdit::normalised).
// nullopt with fewer than two beats.
std::optional<BeatGrid> setGridFrom(const Result& result);

// The stems' spectral centroids (Hz) from `result`'s curves on the set's beats 0..beatCount-1 (beat i is
// grid.firstBeat + i beat lengths): each takes the server beat its middle falls in (the last one closed by the median
// spacing), else 0. Stems by role in the set's slots: bass 0, drums 1, music 2, vocals 3. All empty without curves or
// with curves that break the contract's shape (beat_count not the number of beats, a role missing, an array short).
std::array<std::vector<double>, 4> centroidsOnSetGrid(const Result& result, const BeatGrid& grid, int beatCount);
} // namespace analyze

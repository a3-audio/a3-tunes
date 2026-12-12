// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
// The GRID page's model (mockup tunes-pages-stem-grid-cue, approved 2026-12-12): the track's one constant-tempo
// grid (a3t analysis.grid: firstBeat, bpm, beatsPerBar) and analysis.bpm, edited by hand. Every edit is one
// undo step and marks the grid corrected (set by hand; analysis never overwrites it, format spec 5.2) with the
// method "manual". firstBeat is the bar's one (beat 0); events are stored in beats, so an edit moves them with
// the grid. Pure (a3t's model and juce_core only), so the CLI's runner tests it.
#pragma once

#include <a3t/Model.h>

#include <deque>
#include <optional>
#include <vector>

namespace beatgrid
{
// The tempo a hand edit may give; outside it an edit is refused.
constexpr double minBpm = 20.0, maxBpm = 400.0;
// The BPM keys' step and the SHIFT keys' fine step.
constexpr double nudgeBpm = 0.01, nudgeSeconds = 0.010;
// TAP: a pause longer than this starts a new series; the average is over the last taps only.
constexpr double tapResetSeconds = 2.0;
constexpr int tapsKept = 8;
// The undo history's depth.
constexpr int undoDepth = 200;

// A beat line of the grid; `barNumber` counts from 1 at firstBeat (0 and below before it).
struct Line
{
    double seconds = 0.0;
    bool bar = false;
    int barNumber = 0;
};
} // namespace beatgrid

class BeatGridEdit
{
public:
    BeatGridEdit() = default;
    BeatGridEdit(std::optional<a3t::Grid>, std::optional<double> analysisBpm);

    const std::optional<a3t::Grid>& grid() const { return now.grid; }
    // analysis.bpm as it will be written (the grid's tempo once edited).
    std::optional<double> bpm() const { return now.bpm; }
    bool dirty() const { return !(now == baseline); }
    // Why the last edit was refused; empty after one that was taken.
    const juce::String& why() const { return refusal; }

    // Each returns whether it changed anything (refused: why() says why).
    bool setBpm(double);
    bool nudgeBpm(int steps);       // steps of beatgrid::nudgeBpm
    bool scaleBpm(double factor);   // x2, /2
    bool shiftBeats(int beats);     // the grid later (+) or earlier (-) by whole beats
    bool shiftSeconds(double seconds);
    bool setBarOneAt(double seconds); // a bar's one at `seconds`, numbering kept as near as it can be
    bool shiftBars(int bars);       // bar one a bar later (+) or earlier (-)
    // TAP's tempo: taps in a row (no other edit between) are one undo step.
    bool tapBpm(double);

    bool canUndo() const { return !undoStack.empty(); }
    bool canRedo() const { return !redoStack.empty(); }
    bool undo();
    bool redo();
    // Back to the grid as loaded or last saved; the history goes.
    void revert();
    // What is shown now is what the file holds.
    void markSaved();

    // The grid and analysis.bpm into `analysis`; nothing else of it changes.
    void applyTo(a3t::Analysis&) const;

    // Every beat line in [from, to] into `lines` (cleared first); none without a grid.
    void linesBetween(double from, double to, std::vector<beatgrid::Line>& lines) const;

private:
    struct State
    {
        std::optional<a3t::Grid> grid;
        std::optional<double> bpm;
        bool operator==(const State&) const;
    };

    bool needGrid();
    bool takeBpm(double bpm, bool tap);
    bool change(State next, bool tap = false);
    void refuse(const juce::String&);

    State baseline, now;
    std::deque<State> undoStack;
    std::vector<State> redoStack;
    bool lastWasTap = false;
    juce::String refusal;
};

// TAP: the tempo of the taps so far, from the second tap of a series on.
class TapTempo
{
public:
    std::optional<double> tap(double nowSeconds);

private:
    std::deque<double> taps;
};

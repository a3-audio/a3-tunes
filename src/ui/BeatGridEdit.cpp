// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "BeatGridEdit.h"

#include <cmath>

namespace
{
const char* const manualMethod = "manual";

bool sameGrid(const a3t::Grid& a, const a3t::Grid& b)
{
    return a.firstBeat == b.firstBeat && a.bpm == b.bpm && a.beatsPerBar == b.beatsPerBar
           && a.gridVersion == b.gridVersion && a.corrected == b.corrected && a.method == b.method;
}

double beatSeconds(const a3t::Grid& grid)
{
    return 60.0 / grid.bpm;
}

double barSeconds(const a3t::Grid& grid)
{
    return beatSeconds(grid) * std::max(1, grid.beatsPerBar);
}
} // namespace

bool BeatGridEdit::State::operator==(const State& other) const
{
    if (bpm != other.bpm || grid.has_value() != other.grid.has_value())
        return false;
    return !grid || sameGrid(*grid, *other.grid);
}

BeatGridEdit::BeatGridEdit(std::optional<a3t::Grid> grid, std::optional<double> analysisBpm)
{
    baseline = {std::move(grid), analysisBpm};
    now = baseline;
}

void BeatGridEdit::refuse(const juce::String& text)
{
    refusal = text;
}

bool BeatGridEdit::change(State next, bool tap)
{
    refusal = {};
    if (next == now)
        return false;
    next.grid->corrected = true;
    next.grid->method = juce::String(manualMethod);
    next.bpm = next.grid->bpm;
    if (!(tap && lastWasTap))
    {
        undoStack.push_back(now);
        if ((int)undoStack.size() > beatgrid::undoDepth)
            undoStack.pop_front();
    }
    redoStack.clear();
    now = std::move(next);
    lastWasTap = tap;
    return true;
}

bool BeatGridEdit::needGrid()
{
    if (now.grid)
        return true;
    refuse("No grid yet: type its BPM first");
    return false;
}

bool BeatGridEdit::takeBpm(double bpm, bool tap)
{
    if (!std::isfinite(bpm) || bpm < beatgrid::minBpm || bpm > beatgrid::maxBpm)
    {
        refuse("A tempo between " + juce::String(beatgrid::minBpm, 0) + " and " + juce::String(beatgrid::maxBpm, 0)
               + " BPM");
        return false;
    }
    auto next = now;
    if (!next.grid)
        next.grid = a3t::Grid{}; // bar one at the start, four beats a bar
    next.grid->bpm = bpm;
    return change(std::move(next), tap);
}

bool BeatGridEdit::setBpm(double bpm)
{
    return takeBpm(bpm, false);
}

bool BeatGridEdit::tapBpm(double bpm)
{
    return takeBpm(bpm, true);
}

bool BeatGridEdit::nudgeBpm(int steps)
{
    return needGrid() && setBpm(now.grid->bpm + steps * beatgrid::nudgeBpm);
}

bool BeatGridEdit::scaleBpm(double factor)
{
    return needGrid() && setBpm(now.grid->bpm * factor);
}

bool BeatGridEdit::shiftSeconds(double seconds)
{
    if (!needGrid())
        return false;
    auto next = now;
    next.grid->firstBeat += seconds;
    return change(std::move(next));
}

bool BeatGridEdit::shiftBeats(int beats)
{
    return needGrid() && shiftSeconds(beats * beatSeconds(*now.grid));
}

bool BeatGridEdit::shiftBars(int bars)
{
    return needGrid() && shiftSeconds(bars * barSeconds(*now.grid));
}

bool BeatGridEdit::setBarOneAt(double seconds)
{
    if (!needGrid())
        return false;
    const auto bar = barSeconds(*now.grid);
    const auto bars = std::round((seconds - now.grid->firstBeat) / bar);
    auto next = now;
    next.grid->firstBeat = seconds - bars * bar;
    return change(std::move(next));
}

bool BeatGridEdit::undo()
{
    if (undoStack.empty())
        return false;
    redoStack.push_back(now);
    now = undoStack.back();
    undoStack.pop_back();
    lastWasTap = false;
    return true;
}

bool BeatGridEdit::redo()
{
    if (redoStack.empty())
        return false;
    undoStack.push_back(now);
    now = redoStack.back();
    redoStack.pop_back();
    lastWasTap = false;
    return true;
}

void BeatGridEdit::revert()
{
    now = baseline;
    undoStack.clear();
    redoStack.clear();
    lastWasTap = false;
    refusal = {};
}

void BeatGridEdit::markSaved()
{
    baseline = now;
}

void BeatGridEdit::applyTo(a3t::Analysis& analysis) const
{
    if (now.grid)
    {
        // Keep the stored grid's unknown keys: only the known fields are the edit's.
        const auto extra = analysis.grid ? analysis.grid->extra : now.grid->extra;
        analysis.grid = now.grid;
        analysis.grid->extra = extra;
    }
    if (now.bpm)
        analysis.bpm = now.bpm;
}

void BeatGridEdit::linesBetween(double from, double to, std::vector<beatgrid::Line>& lines) const
{
    lines.clear();
    if (!now.grid || !(now.grid->bpm > 0.0) || !(to >= from))
        return;
    const auto& grid = *now.grid;
    const auto beat = beatSeconds(grid);
    const auto perBar = std::max(1, grid.beatsPerBar);
    for (auto n = (long long)std::ceil((from - grid.firstBeat) / beat); grid.firstBeat + (double)n * beat <= to; ++n)
    {
        const auto inBar = ((n % perBar) + perBar) % perBar;
        const auto barIndex = (n - inBar) / perBar; // floor division
        lines.push_back({grid.firstBeat + (double)n * beat, inBar == 0, (int)barIndex + 1});
    }
}

std::optional<double> TapTempo::tap(double nowSeconds)
{
    if (!taps.empty() && (nowSeconds - taps.back() > beatgrid::tapResetSeconds || nowSeconds <= taps.back()))
        taps.clear();
    taps.push_back(nowSeconds);
    while ((int)taps.size() > beatgrid::tapsKept)
        taps.pop_front();
    if (taps.size() < 2)
        return std::nullopt;
    return 60.0 * (double)(taps.size() - 1) / (taps.back() - taps.front());
}

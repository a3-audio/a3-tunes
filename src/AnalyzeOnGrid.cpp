// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "AnalyzeOnGrid.h"

#include <algorithm>
#include <cmath>

namespace analyze
{
namespace
{
int nearestBar(double seconds, const BeatGrid& grid, int beatsPerBar)
{
    return (int) std::lround(grid.beatsAt(seconds) / beatsPerBar);
}
} // namespace

std::optional<int> barLineOnGrid(double seconds, const BeatGrid& grid, int beatsPerBar, double lengthBeats)
{
    if (!grid.isValid() || beatsPerBar <= 0)
        return std::nullopt;
    const auto bar = nearestBar(seconds, grid, beatsPerBar);
    const auto at = grid.firstBeat + (double) bar * beatsPerBar * grid.beatLength();
    if (at < 0.0 || (double) bar * beatsPerBar >= lengthBeats)
        return std::nullopt;
    return bar;
}

Result onSetGrid(const Result& result, const BeatGrid& grid, int beatsPerBar, double lengthBeats)
{
    auto placed = result;
    placed.events.clear();
    placed.cues.clear();
    if (!grid.isValid() || beatsPerBar <= 0)
        return placed;

    const auto lastBar = (int) std::floor(lengthBeats / beatsPerBar);
    for (auto event : result.events)
    {
        const auto start = barLineOnGrid(event.start, grid, beatsPerBar, lengthBeats);
        if (!start)
            continue;
        event.startBar = *start;
        event.endBar = std::clamp(nearestBar(event.end, grid, beatsPerBar), *start, std::max(*start, lastBar));
        placed.events.push_back(event);
    }
    for (auto cue : result.cues)
        if (const auto bar = barLineOnGrid(cue.time, grid, beatsPerBar, lengthBeats))
        {
            cue.bar = *bar;
            placed.cues.push_back(cue);
        }
    return placed;
}
} // namespace analyze

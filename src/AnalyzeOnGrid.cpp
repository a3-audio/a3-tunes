// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "AnalyzeOnGrid.h"

#include "GridEdit.h"

#include <algorithm>
#include <cmath>
#include <limits>

namespace analyze
{
namespace
{
double medianInterval(const std::vector<double>& beats)
{
    std::vector<double> intervals;
    for (size_t i = 1; i < beats.size(); ++i)
        intervals.push_back(beats[i] - beats[i - 1]);
    std::nth_element(intervals.begin(), intervals.begin() + (long) intervals.size() / 2, intervals.end());
    return intervals[intervals.size() / 2];
}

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

std::optional<BeatGrid> setGridFrom(const Result& result)
{
    const auto& beats = result.beats;
    if (beats.size() < 2)
        return std::nullopt;
    const auto guess = result.bpm > 0.0 ? 60.0 / result.bpm : medianInterval(beats);
    if (!(guess > 0.0))
        return std::nullopt;
    // Each beat is numbered from the one before it (a gap of two beats counts two), so a guess that is a little
    // off never drifts by a whole beat over a long track; then the line t = phase + period * number through them.
    double sumN = 0, sumT = 0, sumNN = 0, sumNT = 0;
    // The first downbeat's number puts a bar line on it; without downbeats the first beat is one.
    const auto one = result.downbeats.empty() ? beats.front() : result.downbeats.front();
    double n = 0, oneNumber = 0, oneDistance = std::numeric_limits<double>::max();
    for (size_t i = 0; i < beats.size(); ++i)
    {
        const auto t = beats[i];
        if (i > 0)
            n += std::max(1.0, std::round((t - beats[i - 1]) / guess));
        if (std::abs(t - one) < oneDistance)
        {
            oneDistance = std::abs(t - one);
            oneNumber = n;
        }
        sumN += n;
        sumT += t;
        sumNN += n * n;
        sumNT += n * t;
    }
    const auto count = (double) beats.size();
    const auto spread = count * sumNN - sumN * sumN;
    if (spread <= 0.0)
        return std::nullopt;
    const auto period = (count * sumNT - sumN * sumT) / spread;
    if (!(period > 0.0))
        return std::nullopt;
    const auto phase = (sumT - period * sumN) / count;

    const auto normal = GridEdit::normalised({60.0 / period, phase + period * oneNumber});
    BeatGrid grid;
    grid.bpm = normal.bpm;
    grid.firstBeat = normal.firstBeat;
    return grid;
}
} // namespace analyze

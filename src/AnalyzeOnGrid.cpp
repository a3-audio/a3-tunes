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

// The set's stem slot of a curves role (the contract's section 3.10), -1 for another.
int slotOfRole(const juce::String& role)
{
    const juce::StringArray roles{"bass", "drums", "music", "vocals"};
    return roles.indexOf(role);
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

std::array<std::vector<double>, 4> centroidsOnSetGrid(const Result& result, const BeatGrid& grid, int beatCount)
{
    std::array<std::vector<double>, 4> none;
    const auto serverBeats = result.beats.size();
    const auto& curves = result.curves;
    const auto* stems = curves["stems"].getArray();
    if (!curves.isObject() || stems == nullptr || serverBeats < 2 || !grid.isValid() || beatCount <= 0
        || (int) curves["beat_count"] != (int) serverBeats)
        return none;
    std::array<const juce::Array<juce::var>*, 4> centroidOf{};
    for (const auto& stem : *stems)
    {
        const auto slot = slotOfRole(stem["role"].toString());
        const auto* centroid = stem["centroid_hz"].getArray();
        if (slot < 0 || centroid == nullptr || (size_t) centroid->size() != serverBeats)
            return none;
        centroidOf[(size_t) slot] = centroid;
    }
    if (std::find(centroidOf.begin(), centroidOf.end(), nullptr) != centroidOf.end())
        return none;
    const auto end = result.beats.back() + medianInterval(result.beats);
    std::array<std::vector<double>, 4> centroids;
    for (size_t slot = 0; slot < centroids.size(); ++slot)
        centroids[slot].assign((size_t) beatCount, 0.0);
    for (int beat = 0; beat < beatCount; ++beat)
    {
        const auto middle = grid.firstBeat + (beat + 0.5) * grid.beatLength();
        if (middle < result.beats.front() || middle >= end)
            continue;
        const auto at = (size_t) (std::upper_bound(result.beats.begin(), result.beats.end(), middle) - result.beats.begin()) - 1;
        for (size_t slot = 0; slot < centroids.size(); ++slot)
            centroids[slot][(size_t) beat] = (double) (*centroidOf[slot])[(int) at];
    }
    return centroids;
}
} // namespace analyze

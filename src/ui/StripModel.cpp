// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "StripModel.h"

#include "A3tAdapter.h"

#include <algorithm>
#include <cmath>

std::vector<int> rowsFor(StripMode mode, int audioTracks)
{
    if (audioTracks <= 0)
        return {};
    if (mode == StripMode::original)
        return {0};
    std::vector<int> rows;
    for (int track = 1; track < audioTracks; ++track)
        rows.push_back(track);
    return rows;
}

std::optional<double> beatToSeconds(const a3t::A3tData& data, double beat)
{
    const auto grid = a3tadapter::gridFrom(data.analysis);
    if (!grid || !std::isfinite(beat))
        return std::nullopt;
    return grid->firstBeat + beat * 60.0 / grid->bpm;
}

int eventAt(const std::vector<a3t::Event>& sortedEvents, const a3t::A3tData& data, int stem, double seconds,
            double toleranceSeconds)
{
    int best = -1;
    double bestDistance = toleranceSeconds;
    for (size_t i = 0; i < sortedEvents.size(); ++i)
    {
        if (sortedEvents[i].stem != stem)
            continue;
        const auto at = beatToSeconds(data, sortedEvents[i].beat);
        if (!at)
            return -1;
        const auto distance = std::abs(*at - seconds);
        if (distance <= bestDistance)
        {
            best = (int)i;
            bestDistance = distance;
        }
    }
    return best;
}

std::pair<int, int> peakRange(const a3t::Waveform& waveform, int track, long long firstColumn, long long endColumn)
{
    const auto columns = (long long)waveform.columns();
    if (track < 0 || track >= waveform.tracks)
        return {0, 0};
    firstColumn = std::max(0LL, firstColumn);
    endColumn = std::min(columns, endColumn);
    int low = 0, high = 0;
    const auto base = (size_t)track * (size_t)columns * 2;
    for (auto c = firstColumn; c < endColumn; ++c)
    {
        low = std::min(low, (int)waveform.peaks[base + (size_t)c * 2]);
        high = std::max(high, (int)waveform.peaks[base + (size_t)c * 2 + 1]);
    }
    return {low, high};
}

double zoomedSpan(double spanSeconds, float wheelDelta)
{
    constexpr double stepFactor = 1.25;
    const auto zoomed = spanSeconds * std::pow(stepFactor, -(double)wheelDelta);
    return std::clamp(zoomed, minStripSpanSeconds, maxStripSpanSeconds);
}

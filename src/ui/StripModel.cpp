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

juce::String rowName(int audioTrack)
{
    return audioTrack == 0 ? juce::String("Original") : "Stem " + juce::String(audioTrack);
}

juce::String shotGlyph(const a3t::Event& event)
{
    if (event.type != a3t::EventType::shot)
        return {};
    switch (event.shape)
    {
    case a3t::Shape::orbit: return event.reversed ? "<" : ">";
    case a3t::Shape::ping: return "C";
    case a3t::Shape::rise: return "R";
    case a3t::Shape::scat: return "S";
    }
    return {};
}

juce::String modeName(StripMode mode)
{
    return mode == StripMode::stems ? "stems" : "original";
}

std::optional<double> beatToSeconds(const a3t::A3tData& data, double beat)
{
    const auto grid = a3tadapter::gridFrom(data.analysis);
    if (!grid || !std::isfinite(beat))
        return std::nullopt;
    return grid->firstBeat + beat * 60.0 / grid->bpm;
}

std::optional<double> secondsToBeat(const a3t::A3tData& data, double seconds)
{
    const auto grid = a3tadapter::gridFrom(data.analysis);
    if (!grid || !std::isfinite(seconds))
        return std::nullopt;
    return (seconds - grid->firstBeat) * grid->bpm / 60.0;
}

juce::String barBeatText(const a3t::A3tData& data, double seconds)
{
    const auto beat = secondsToBeat(data, seconds);
    if (!beat)
        return "-";
    const auto perBar = data.analysis.grid && data.analysis.grid->beatsPerBar >= 1 && data.analysis.grid->beatsPerBar <= 32
                            ? data.analysis.grid->beatsPerBar
                            : 4;
    // A small epsilon so a time that is a beat's exact time reads as that beat despite rounding.
    const auto whole = (long long)std::floor(*beat + 1e-9);
    const auto bar = (long long)std::floor((double)whole / perBar);
    const auto inBar = whole - bar * perBar;
    return juce::String(bar + 1) + "." + juce::String(inBar + 1);
}

juce::String clockText(double seconds)
{
    const auto ms = std::isfinite(seconds) && seconds > 0.0 ? (long long)std::llround(seconds * 1000.0) : 0LL;
    return juce::String(ms / 60000) + ":" + juce::String((ms / 1000) % 60).paddedLeft('0', 2) + "."
           + juce::String(ms % 1000).paddedLeft('0', 3);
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

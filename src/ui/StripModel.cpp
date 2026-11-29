// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "StripModel.h"

#include "A3tAdapter.h"

#include <algorithm>
#include <cmath>
#include <memory>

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

namespace
{
std::optional<eventmarkers::Kind> edgeKind(a3t::EventType type)
{
    switch (type)
    {
    case a3t::EventType::setpos: return eventmarkers::Kind::posSet;
    case a3t::EventType::resetpos: return eventmarkers::Kind::posReset;
    case a3t::EventType::setwidth: return eventmarkers::Kind::widthSet;
    case a3t::EventType::resetwidth: return eventmarkers::Kind::widthReset;
    default: return std::nullopt;
    }
}

// The active position and width events as the shared model sees them, with their runs and paths:
// the deck's own rule (markersFrom over the tables the deck plays), looked up by slot below.
std::vector<eventmarkers::Marker> edgeRuns(const std::vector<a3t::Event>& events)
{
    // On the heap: a table is about 0.28 MB.
    auto positions = std::make_unique<a3tadapter::PositionTable>();
    auto widths = std::make_unique<a3tadapter::WidthTable>();
    a3tadapter::positionsFrom(events, *positions);
    a3tadapter::widthsFrom(events, *widths);
    return eventmarkers::markersFrom(stemevents::EventList{}, *positions, *widths);
}

// The tables hold active events only, so an inactive one keeps no run (nor does one the tables
// refused).
std::optional<eventmarkers::Marker> markerFor(const a3t::Event& event, const std::vector<eventmarkers::Marker>& runs)
{
    if (event.type == a3t::EventType::shot)
    {
        const auto shots = a3tadapter::shotsFrom({event});
        if (shots.empty())
            return std::nullopt;
        return eventmarkers::markerOf(shots.front());
    }
    const auto kind = edgeKind(event.type);
    if (!kind)
        return std::nullopt;
    eventmarkers::Marker marker;
    marker.stem = event.stem;
    marker.beat = event.beat;
    marker.kind = *kind;
    marker.active = event.active;
    if (!event.active)
        return marker;
    const auto run = std::find_if(runs.begin(), runs.end(), [&marker](const eventmarkers::Marker& m) {
        return m.stem == marker.stem && m.beat == marker.beat && m.kind == marker.kind;
    });
    if (run != runs.end())
    {
        marker.lengthBeats = run->lengthBeats;
        marker.pathBeats = run->pathBeats;
    }
    return marker;
}
} // namespace

std::vector<StripMarker> stripMarkers(const std::vector<a3t::Event>& events, const a3t::A3tData& data, double trackSeconds)
{
    std::vector<StripMarker> out(events.size());
    const auto grid = a3tadapter::gridFrom(data.analysis);
    if (!grid)
        return out;
    const auto runs = edgeRuns(events);
    for (size_t i = 0; i < events.size(); ++i)
    {
        const auto marker = markerFor(events[i], runs);
        if (!marker)
            continue;
        auto& shown = out[i];
        shown.marker = *marker;
        shown.shown = true;
        shown.seconds = eventmarkers::eventSeconds(*marker, grid->firstBeat, grid->bpm);
        shown.runEndSeconds = marker->active
                                  ? eventmarkers::lengthEndSeconds(*marker, grid->firstBeat, grid->bpm, trackSeconds)
                                  : shown.seconds;
        shown.pathEndSeconds = marker->active && marker->pathBeats > 0.0
                                   ? eventmarkers::pathEndSeconds(*marker, grid->firstBeat, grid->bpm, trackSeconds)
                                   : shown.seconds;
    }
    return out;
}

int markerAt(const std::vector<StripMarker>& markers, float x, float y, const eventmarkers::Window& window)
{
    auto best = -1;
    auto bestDistance = eventmarkers::fingertipRadius(window.width, window.height);
    for (size_t i = 0; i < markers.size(); ++i)
    {
        if (!markers[i].shown)
            continue;
        const auto rect = eventmarkers::markerRect(markers[i].marker, markers[i].seconds, window);
        if (!rect)
            continue;
        const auto distance = std::hypot(x - (rect->x + rect->w * 0.5f), y - (rect->y + rect->h * 0.5f));
        if (distance > bestDistance)
            continue;
        best = (int)i;
        bestDistance = distance;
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

// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "StripModel.h"

#include "HotCues.h"

#include "A3tAdapter.h"

#include <juce_gui_basics/juce_gui_basics.h>

#include <algorithm>
#include <cmath>
#include <limits>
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

// The tables hold active events only, so an inactive one keeps no run (nor does one the tables
// refused). `runs` are the model's markers of the tables, looked up by slot.
std::optional<eventmarkers::Marker> edgeMarkerFor(const a3t::Event& event, const std::vector<eventmarkers::Marker>& runs)
{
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

// A shot as the deck holds it (a3tadapter::shotsFrom over all of them, its slot rule and clamps),
// looked up by its slot; none for a shot the deck would drop.
std::optional<eventmarkers::Marker> shotMarkerFor(const a3t::Event& event, const std::vector<stemevents::Event>& shots)
{
    const auto shot = std::find_if(shots.begin(), shots.end(), [&event](const stemevents::Event& s) {
        return s.stem == event.stem && s.beat == event.beat;
    });
    if (shot == shots.end())
        return std::nullopt;
    return eventmarkers::markerOf(*shot);
}
} // namespace

StripMarkerBuilder::StripMarkerBuilder()
    : positions(std::make_unique<a3tadapter::PositionTable>()), widths(std::make_unique<a3tadapter::WidthTable>())
{
}

StripMarkerBuilder::~StripMarkerBuilder() = default;

const std::vector<StripMarker>& StripMarkerBuilder::build(const std::vector<a3t::Event>& events, const a3t::A3tData& data,
                                                          double trackSeconds)
{
    list.assign(events.size(), StripMarker{});
    const auto grid = a3tadapter::gridFrom(data.analysis);
    if (!grid)
        return list;
    a3tadapter::positionsFrom(events, *positions);
    a3tadapter::widthsFrom(events, *widths);
    const auto runs = eventmarkers::markersFrom(stemevents::EventList{}, *positions, *widths);
    const auto shots = a3tadapter::shotsFrom(events);
    for (size_t i = 0; i < events.size(); ++i)
    {
        const auto marker = events[i].type == a3t::EventType::shot ? shotMarkerFor(events[i], shots)
                                                                     : edgeMarkerFor(events[i], runs);
        if (!marker)
            continue;
        auto& shown = list[i];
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
    return list;
}

int markerAt(const std::vector<StripMarker>& markers, float x, float y, const eventmarkers::Window& window)
{
    // A click is rare, so the model's lists are made here rather than kept beside `markers`.
    std::vector<eventmarkers::Marker> models;
    std::vector<double> starts, ends;
    std::vector<int> indices;
    for (size_t i = 0; i < markers.size(); ++i)
    {
        if (!markers[i].shown)
            continue;
        models.push_back(markers[i].marker);
        starts.push_back(markers[i].seconds);
        ends.push_back(markers[i].runEndSeconds);
        indices.push_back((int)i);
    }
    const auto hit = eventmarkers::hitBlock(models, starts, ends, x, y, window);
    return hit < 0 ? -1 : indices[(size_t)hit];
}

namespace
{
int beatsPerBarOf(const a3t::A3tData& data)
{
    const auto& grid = data.analysis.grid;
    return grid && grid->beatsPerBar >= 1 && grid->beatsPerBar <= 32 ? grid->beatsPerBar : 4;
}
} // namespace

double runBars(const a3t::A3tData& data, const StripMarker& marker)
{
    const auto grid = a3tadapter::gridFrom(data.analysis);
    if (!grid || !(marker.runEndSeconds > marker.seconds))
        return 0.0;
    return (marker.runEndSeconds - marker.seconds) * grid->bpm / 60.0 / (double)beatsPerBarOf(data);
}

int barsLeft(const a3t::A3tData& data, const StripMarker& marker, double playheadSeconds)
{
    const auto bars = runBars(data, marker);
    if (!(bars > 0.0) || !(playheadSeconds >= marker.seconds) || !(playheadSeconds < marker.runEndSeconds))
        return 0;
    const auto left = bars * (marker.runEndSeconds - playheadSeconds) / (marker.runEndSeconds - marker.seconds);
    return std::max(1, (int)std::ceil(left - 1e-9));
}

juce::String countdownText(const a3t::A3tData& data, const StripMarker& marker, double playheadSeconds)
{
    const auto grid = a3tadapter::gridFrom(data.analysis);
    if (!grid || !(marker.runEndSeconds > marker.seconds) || !(playheadSeconds >= marker.seconds)
        || !(playheadSeconds < marker.runEndSeconds))
        return {};
    const auto perBar = (long long)beatsPerBarOf(data);
    const auto wholeBeats = [&](double seconds) { return (long long)std::floor(seconds * grid->bpm / 60.0 + 1e-9); };
    const auto left = wholeBeats(marker.runEndSeconds - playheadSeconds);
    const auto total = wholeBeats(marker.runEndSeconds - marker.seconds);
    if (left == total && total % perBar == 0)
        return juce::String(left / perBar);
    return juce::String(left / perBar) + "." + juce::String(left % perBar + 1);
}

std::vector<BarLabel> barLabels(const a3t::A3tData& data, double startSeconds, double endSeconds, double minSpacingSeconds)
{
    const auto grid = a3tadapter::gridFrom(data.analysis);
    if (!grid || !std::isfinite(startSeconds) || !std::isfinite(endSeconds) || endSeconds < startSeconds)
        return {};
    const auto barSeconds = (double)beatsPerBarOf(data) * 60.0 / grid->bpm;
    auto step = 1;
    while ((double)step * barSeconds < minSpacingSeconds && step < (1 << 20))
        step *= 2;

    const auto firstBar = std::max(0LL, (long long)std::ceil((startSeconds - grid->firstBeat) / barSeconds - 1e-9));
    const auto alignedFirst = (firstBar + step - 1) / step * step; // bar index (from 0) divisible by step
    std::vector<BarLabel> labels;
    for (auto index = alignedFirst;; index += step)
    {
        const auto seconds = grid->firstBeat + (double)index * barSeconds;
        if (seconds > endSeconds)
            break;
        labels.push_back({seconds, (int)index + 1});
    }
    return labels;
}

namespace
{
juce::String phraseName(const a3t::Phrase& phrase)
{
    if (phrase.label.isNotEmpty())
        return phrase.label;
    using Kind = a3t::Phrase::Kind;
    switch (phrase.kind)
    {
        case Kind::intro: return "Intro";
        case Kind::up: return "Up";
        case Kind::down: return "Down";
        case Kind::chorus: return "Chorus";
        case Kind::bridge: return "Bridge";
        case Kind::outro: return "Outro";
    }
    return {};
}

// A hot cue's pad letter, "CUE" for any other cue.
juce::String cueLetter(const a3t::Cue& cue)
{
    if (cue.kind == a3t::Cue::Kind::hot && cue.slot >= 0 && cue.slot < 26)
        return juce::String::charToString((juce::juce_wchar)('A' + cue.slot));
    return "CUE";
}

juce::String cueName(const a3t::Cue& cue)
{
    return cue.name.isNotEmpty() ? cue.name : cueLetter(cue);
}
} // namespace

std::vector<StripFlag> stripFlags(const a3t::A3tData& data)
{
    return stripFlags(data.phrases, data.cues);
}

std::vector<StripFlag> stripFlags(const std::vector<a3t::Phrase>& phrases, const std::vector<a3t::Cue>& cues)
{
    std::vector<StripFlag> flags;
    for (const auto& phrase : phrases)
        flags.push_back({StripFlag::Kind::section, phrase.start, phraseName(phrase), std::nullopt});
    for (const auto& cue : cues)
    {
        std::optional<juce::Colour> colour;
        if (cue.kind == a3t::Cue::Kind::hot)
            colour = HotCues::colourOfCue(cue);
        flags.push_back({StripFlag::Kind::cue, cue.time, cueName(cue), colour, cueLetter(cue), cue.name});
    }
    std::stable_sort(flags.begin(), flags.end(), [](const StripFlag& a, const StripFlag& b) { return a.seconds < b.seconds; });
    return flags;
}

float chipFontHeight(float blockHeight)
{
    return blockHeight * chipFontShare;
}

ChipFit chipFit(float fullWidth, float glyphWidth, float available, float padding)
{
    if (fullWidth + padding <= available)
        return ChipFit::full;
    if (glyphWidth + padding <= available)
        return ChipFit::glyphOnly;
    return ChipFit::none;
}

juce::Rectangle<float> chipBackingRect(const juce::Rectangle<float>& block, float textWidth, float padding)
{
    const auto left = block.getX() + padding * 0.3f;
    const auto right = std::min(block.getRight(), block.getX() + padding + textWidth + padding * 0.6f);
    return {left, block.getY(), std::max(0.0f, right - left), block.getHeight()};
}

juce::Rectangle<float> nowTagRect(const juce::Rectangle<float>& block)
{
    constexpr float widthShare = 2.3f, heightShare = 0.5f, marginShare = 0.2f; // of the block's height
    const auto height = block.getHeight();
    const auto tagHeight = height * heightShare, tagWidth = height * widthShare;
    return {block.getRight() - height * marginShare - tagWidth, block.getY() + (height - tagHeight) * 0.5f, tagWidth, tagHeight};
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

std::pair<int, int> mixedPeakRange(const a3t::Waveform& waveform, long long firstColumn, long long endColumn)
{
    int low = 0, high = 0;
    for (int audioTrack = waveform.tracks > 1 ? 1 : 0; audioTrack < waveform.tracks; ++audioTrack)
    {
        const auto [l, h] = peakRange(waveform, audioTrack, firstColumn, endColumn);
        low = std::min(low, l);
        high = std::max(high, h);
    }
    return {low, high};
}

juce::Rectangle<float> peakColumnRect(float x, float centre, float scale, int low, int high)
{
    const auto y = low == high ? std::floor(centre) : centre - (float)high * scale;
    return {x, y, 1.0f, std::max(1.0f, (float)(high - low) * scale)};
}

// Read as JUCE's Viewport reads a wheel: the deltas already say where the content goes, so isReversed (the device's
// own direction, natural scrolling) does not turn it around; positive moves the view to what came before.
std::optional<double> wheelScrollSeconds(const juce::MouseWheelDetails& wheel, const juce::ModifierKeys& mods,
                                         double spanSeconds)
{
    constexpr double shareOfSpan = 0.64; // per unit of delta: a mouse notch (50/256) moves about an eighth of the view
    if (mods.isCtrlDown())
        return std::nullopt; // Ctrl + wheel zooms
    const auto sideways = std::abs(wheel.deltaX) > std::abs(wheel.deltaY);
    const auto delta = sideways ? wheel.deltaX : wheel.deltaY;
    if (delta == 0.0f)
        return std::nullopt;
    return -(double)delta * spanSeconds * shareOfSpan;
}

double FollowingView::anchor(double playheadSeconds, double lengthSeconds) const
{
    if (offset == 0.0)
        return playheadSeconds;
    return std::clamp(playheadSeconds + offset, 0.0, std::max(0.0, lengthSeconds));
}

void FollowingView::scrollBy(double seconds, double playheadSeconds, double lengthSeconds)
{
    if (lengthSeconds <= 0.0 || !std::isfinite(seconds))
        return;
    offset = std::clamp(anchor(playheadSeconds, lengthSeconds) + seconds, 0.0, lengthSeconds) - playheadSeconds;
}

double zoomedSpan(double spanSeconds, float wheelDelta)
{
    constexpr double stepFactor = 1.25;
    const auto zoomed = spanSeconds * std::pow(stepFactor, -(double)wheelDelta);
    return std::clamp(zoomed, minStripSpanSeconds, maxStripSpanSeconds);
}

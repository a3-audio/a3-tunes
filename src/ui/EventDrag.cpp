// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "EventDrag.h"

#include "EditFlow.h"
#include "LengthTile.h"

#include <algorithm>
#include <cmath>
#include <optional>

namespace eventdrag
{
namespace
{
constexpr double tolerance = 1e-9; // beats: float arithmetic on the grid

// The LENGTH detent nearest `targetBeats` among those `fits` allows; none when not one fits.
template <typename Fits>
std::optional<double> nearestLength(double targetBeats, int beatsPerBar, Fits fits)
{
    std::optional<double> best;
    for (const auto bars : LengthTile::presets())
    {
        const auto beats = bars * beatsPerBar;
        if (!fits(beats))
            continue;
        if (!best || std::abs(beats - targetBeats) < std::abs(*best * beatsPerBar - targetBeats))
            best = bars;
    }
    return best;
}

Span movedBody(Span original, bool shot, double deltaBeats, bool free, const Limits& limits)
{
    const auto length = shot ? original.bars * limits.beatsPerBar : 0.0;
    const auto lowest = std::min(limits.firstBeat, original.beat);
    const auto highest = std::max(limits.lastBeat - length, original.beat);
    if (free)
        return {std::clamp(original.beat + deltaBeats, lowest, highest), original.bars};
    const auto earliest = std::ceil(lowest - original.beat - tolerance);
    const auto latest = std::floor(highest - original.beat + tolerance);
    return {original.beat + std::clamp(std::round(deltaBeats), earliest, std::max(earliest, latest)), original.bars};
}

Span movedEnd(Span original, double deltaBeats, const Limits& limits)
{
    const auto perBar = limits.beatsPerBar;
    const auto bars = nearestLength(original.bars * perBar + deltaBeats, perBar, [&](double beats) {
        return original.beat + beats <= limits.lastBeat + tolerance;
    });
    return {original.beat, bars.value_or(original.bars)};
}

Span movedStart(Span original, double deltaBeats, const Limits& limits)
{
    const auto perBar = limits.beatsPerBar;
    const auto end = original.beat + original.bars * perBar;
    const auto bars = nearestLength(end - (original.beat + deltaBeats), perBar,
                                    [&](double beats) { return end - beats >= limits.firstBeat - tolerance; });
    if (!bars)
        return original;
    return {end - *bars * perBar, *bars};
}

juce::String barsWord(double bars)
{
    if (bars == 0.25)
        return "1/4 bar";
    if (bars == 0.5)
        return "1/2 bar";
    const auto number = bars == std::floor(bars) ? juce::String((int)bars) : juce::String(bars);
    return number + (bars == 1.0 ? " bar" : " bars");
}
} // namespace

float edgeWidth(const juce::Rectangle<float>& block)
{
    return std::min(block.getHeight() * edgeOfHeight, block.getWidth() * edgeOfWidth);
}

Zone zoneAt(const juce::Rectangle<float>& block, juce::Point<float> point, bool resizable)
{
    if (!block.contains(point))
        return Zone::none;
    if (!resizable)
        return Zone::body;
    const auto edge = edgeWidth(block);
    if (point.x < block.getX() + edge)
        return Zone::start;
    if (point.x >= block.getRight() - edge)
        return Zone::end;
    return Zone::body;
}

juce::Rectangle<float> edgeArea(const juce::Rectangle<float>& block, Zone edge, bool resizable)
{
    if (!resizable || (edge != Zone::start && edge != Zone::end))
        return {};
    const auto width = edgeWidth(block);
    return edge == Zone::start ? block.withWidth(width) : block.withLeft(block.getRight() - width);
}

juce::MouseCursor::StandardCursorType cursorFor(Zone zone)
{
    switch (zone)
    {
    case Zone::start:
    case Zone::end: return juce::MouseCursor::LeftRightResizeCursor;
    case Zone::body: return juce::MouseCursor::DraggingHandCursor;
    case Zone::none: break;
    }
    return juce::MouseCursor::NormalCursor;
}

Span dragged(Span original, bool shot, Zone zone, double deltaBeats, bool free, const Limits& limits)
{
    if (zone == Zone::body)
        return movedBody(original, shot, deltaBeats, free, limits);
    if (!shot)
        return original;
    if (zone == Zone::end)
        return movedEnd(original, deltaBeats, limits);
    if (zone == Zone::start)
        return movedStart(original, deltaBeats, limits);
    return original;
}

juce::String doneText(Zone zone, Span span, int beatsPerBar)
{
    const auto end = span.beat + span.bars * std::max(1, beatsPerBar);
    switch (zone)
    {
    case Zone::body: return "Moved to " + editflow::barText(span.beat, beatsPerBar);
    case Zone::end: return "Length " + barsWord(span.bars) + ", ends " + editflow::barText(end, beatsPerBar);
    case Zone::start:
        return "Starts " + editflow::barText(span.beat, beatsPerBar) + ", length " + barsWord(span.bars);
    case Zone::none: break;
    }
    return {};
}
} // namespace eventdrag

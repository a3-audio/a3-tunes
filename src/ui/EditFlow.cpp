// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "EditFlow.h"

#include <algorithm>
#include <cmath>

namespace editflow
{
int step(int selected, int count, bool forward)
{
    if (count <= 0)
        return -1;
    if (selected < 0 || selected >= count)
        return forward ? 0 : count - 1;
    return std::clamp(selected + (forward ? 1 : -1), 0, count - 1);
}

juce::String countText(int selected, int count)
{
    if (selected >= 0 && selected < count)
        return "event " + juce::String(selected + 1) + " of " + juce::String(count);
    return count > 0 ? juce::String(count) + " events" : juce::String("no events");
}

juce::String barText(double beat, int beatsPerBar)
{
    const auto perBar = std::max(1, beatsPerBar);
    const auto whole = (int)std::floor(beat);
    const auto bar = (int)std::floor((double)whole / perBar);
    return "bar " + juce::String(bar + 1) + "." + juce::String(whole - bar * perBar + 1);
}

double endBeat(const a3t::Event& event, int beatsPerBar)
{
    const auto perBar = (double)std::max(1, beatsPerBar);
    if (event.type == a3t::EventType::shot)
        return event.beat + event.bars * perBar;
    if (!event.path.empty())
        return event.beat + event.path.back().beatOffset;
    if (!event.widthPath.empty())
        return event.beat + event.widthPath.back().beatOffset;
    return event.beat + perBar;
}

std::optional<BeatSpan> listenLoop(double eventStart, double eventEnd, double trackStart, double trackEnd,
                                   int beatsPerBar)
{
    // A grid's beats are doubles: a hair off a bar line is on it, not a bar more.
    constexpr double hair = 1e-6;
    const auto bar = (double)std::max(1, beatsPerBar);
    if (eventStart >= trackEnd - hair)
        return std::nullopt;
    const auto start = std::max(std::floor(eventStart / bar + hair) * bar, trackStart);
    const auto wanted = std::max(1.0, std::ceil((eventEnd - start) / bar - hair));
    const auto fitting = std::floor((trackEnd - start) / bar + hair);
    if (fitting < 1.0)
        return BeatSpan{start, trackEnd};
    return BeatSpan{start, start + std::min(wanted, fitting) * bar};
}

a3t::Event duplicateOf(const a3t::Event& event, int beatsPerBar)
{
    auto copy = event;
    copy.beat = endBeat(event, beatsPerBar);
    copy.origin = a3t::Origin::hand;
    copy.good = false; // a copy nobody has rated
    return copy;
}
} // namespace editflow

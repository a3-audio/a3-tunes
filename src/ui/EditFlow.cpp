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

a3t::Event duplicateOf(const a3t::Event& event, int beatsPerBar)
{
    auto copy = event;
    copy.beat = endBeat(event, beatsPerBar);
    copy.origin = a3t::Origin::hand;
    return copy;
}
} // namespace editflow

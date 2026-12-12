// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "LoopBand.h"

#include "Palette.h"

#include <algorithm>

namespace loopband
{
juce::Rectangle<float> bandOf(juce::Rectangle<float> span)
{
    return span.withHeight(std::max(2.0f, span.getHeight() * bandShare));
}

void paint(juce::Graphics& g, juce::Rectangle<float> span, const ShownLoop& loop, bool inStart, bool inEnd)
{
    if (span.isEmpty())
        return;
    const auto colour = loop.running ? loop.colour : loop.colour.withMultipliedAlpha(idleAlpha);
    if (loop.running)
    {
        g.setColour(loop.colour.withAlpha(veilAlpha));
        g.fillRect(span);
    }
    g.setColour(colour);
    g.fillRect(bandOf(span));
    const auto edge = std::max(1.0f, span.getHeight() * edgeShare * (loop.running ? 2.0f : 1.0f));
    if (inStart)
        g.fillRect(span.withWidth(edge));
    if (inEnd)
        g.fillRect(span.withLeft(span.getRight() - edge));
}
} // namespace loopband

namespace cueloops
{
std::vector<ShownLoop> shown(const HotCues& cues, const LoopModel& loops)
{
    std::vector<ShownLoop> result;
    for (int pad = 0; pad < HotCues::pads; ++pad)
    {
        const auto range = loops.rangeOf(pad);
        if (!range)
            continue;
        const auto running = loops.running() && loops.currentPad() == pad;
        result.push_back({range->in, range->out, cues.isSet(pad) ? cues.colourOf(pad) : palette::loop, running});
    }
    if (loops.current() && loops.currentPad() < 0)
        result.push_back({loops.current()->in, loops.current()->out, palette::loop, loops.running()});
    return result;
}

std::vector<ShownLoop> shown(const std::vector<a3t::Loop>& fileLoops)
{
    std::vector<ShownLoop> result;
    for (const auto& loop : fileLoops)
        result.push_back({loop.in, loop.out, palette::loop, false});
    return result;
}
} // namespace cueloops

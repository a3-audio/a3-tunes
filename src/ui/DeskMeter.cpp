// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "DeskMeter.h"

#include "DeskLook.h"
#include "Palette.h"

#include <algorithm>
#include <cmath>

namespace deskdraw
{
namespace
{
// The zones' tops, of the meter's height (the mockup's, after the desk's LED table).
constexpr float greenTop = 0.58f, yellowTop = 0.74f, orangeTop = 0.88f;
// Shares: the well's corner of its width; its inset (sideways, along); the dark between segments of a
// segment's pitch; the held line of a segment; an unlit segment's trace.
constexpr float wellCornerOfWidth = 0.08f, insetAcross = 0.08f, insetAlong = 0.02f, gapOfPitch = 0.3f,
                holdOfSegment = 0.5f, unlitAlpha = 0.16f;
// The fader, after the mockup's 92 wide tile: the slot of the width and its opacity over the meter; the
// ticks' inset from the edge and their long and short reach; the cap's line of its height and width, its
// corner.
constexpr float slotOfWidth = 2.0f / 92.0f, slotAlpha = 0.55f, tickInset = 5.0f / 92.0f, tickLong = 7.0f / 92.0f,
                tickShort = 4.0f / 92.0f, capLineOfHeight = 0.12f, capLineOfWidth = 0.85f, capCorner = 0.12f;
constexpr int ticks = 10;

const juce::Colour well{0xff08090a};
const juce::Colour slot{0xff050506};
const juce::Colour tick{0xff4a4d54};
const juce::Colour capTop{0xff92959c};
const juce::Colour capBottom{0xff52555c};
} // namespace

Zone zoneOf(int index, int segments)
{
    const auto at = (float)index / (float)std::max(1, segments);
    if (at < greenTop)
        return Zone::green;
    if (at < yellowTop)
        return Zone::yellow;
    if (at < orangeTop)
        return Zone::orange;
    return Zone::red;
}

juce::Colour colourOf(Zone zone)
{
    switch (zone)
    {
        case Zone::green: return juce::Colour(0xff5fd47a);
        case Zone::yellow: return juce::Colour(0xffe6d23a);
        case Zone::orange: return juce::Colour(0xfff09a3a);
        case Zone::red: break;
    }
    return juce::Colour(0xffe5483f);
}

int segmentsLit(float level, int segments)
{
    const auto share = desk::meterShare(level);
    if (!(share > 0.0f))
        return 0;
    return juce::jlimit(1, segments, (int)std::ceil(share * (float)segments));
}

juce::Rectangle<float> segmentArea(juce::Rectangle<float> wellArea, int segments, int index)
{
    const auto inner = wellArea.reduced(std::max(1.0f, wellArea.getWidth() * insetAcross),
                                        std::max(1.0f, wellArea.getHeight() * insetAlong));
    const auto pitch = inner.getHeight() / (float)std::max(1, segments);
    const auto light = std::max(1.0f, pitch * (1.0f - gapOfPitch));
    return {inner.getX(), inner.getBottom() - pitch * (float)(index + 1), inner.getWidth(), light};
}

void paintBar(juce::Graphics& g, juce::Rectangle<float> wellArea, int segments, int lit, int held)
{
    g.setColour(well);
    g.fillRoundedRectangle(wellArea, wellArea.getWidth() * wellCornerOfWidth);
    for (int i = 0; i < segments; ++i)
    {
        const auto colour = colourOf(zoneOf(i, segments));
        g.setColour(i < lit ? colour : colour.withAlpha(unlitAlpha));
        g.fillRect(segmentArea(wellArea, segments, i));
    }
    if (held <= lit || held > segments)
        return;
    const auto top = segmentArea(wellArea, segments, held - 1);
    g.setColour(colourOf(zoneOf(held - 1, segments)));
    g.fillRect(top.withHeight(std::max(1.0f, top.getHeight() * holdOfSegment)));
}

void paintFaderSlot(juce::Graphics& g, juce::Rectangle<float> bounds)
{
    const auto width = bounds.getWidth();
    g.setColour(tick);
    for (int t = 0; t <= ticks; ++t)
    {
        const auto y = bounds.getY() + bounds.getHeight() * (float)t / (float)ticks;
        const auto reach = std::max(1.0f, width * (t % 5 == 0 ? tickLong : tickShort));
        const auto inset = width * tickInset;
        g.fillRect(bounds.getX() + inset, y, reach, 1.0f);
        g.fillRect(bounds.getRight() - inset - reach, y, reach, 1.0f);
    }
    const auto slotArea = bounds.withSizeKeepingCentre(std::max(2.0f, width * slotOfWidth), bounds.getHeight());
    g.setColour(slot.withAlpha(slotAlpha));
    g.fillRect(slotArea);
}

void paintFaderCap(juce::Graphics& g, juce::Rectangle<float> cap, juce::Colour channel)
{
    g.setGradientFill(juce::ColourGradient(capTop, 0.0f, cap.getY(), capBottom, 0.0f, cap.getBottom(), false));
    g.fillRoundedRectangle(cap, cap.getHeight() * capCorner);
    g.setColour(channel);
    g.fillRect(cap.withSizeKeepingCentre(cap.getWidth() * capLineOfWidth, std::max(2.0f, cap.getHeight() * capLineOfHeight)));
}
} // namespace deskdraw

// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "VolumeTile.h"

#include <algorithm>
#include <cmath>

namespace
{
// Shares of the tile's width, from the meter's side to the fader's (mockup "Raised", an 80 wide tile).
constexpr float inset = 7.0f / 80.0f, meterWidth = 10.0f / 80.0f, tickFrom = 18.0f / 80.0f, tickTo = 21.0f / 80.0f,
                numbersFrom = 22.0f / 80.0f, capFrom = 39.0f / 80.0f, capWidth = 28.0f / 80.0f, slotWidth = 6.0f / 80.0f,
                faderTicksFrom = 58.0f / 80.0f;
// Heights, of the width too: the lamp, the gap under it, the letters.
constexpr float lampHeight = 5.0f / 80.0f, lampGap = 3.0f / 80.0f, lettersHeight = 0.13f, halfCapHeight = 0.25f;

juce::Rectangle<float> mirror(juce::Rectangle<float> r, juce::Rectangle<float> area)
{
    return r.withX(area.getX() + area.getRight() - r.getRight());
}
} // namespace

int faderCapHeight(float tileWidth)
{
    return 2 * juce::roundToInt(tileWidth * halfCapHeight);
}

VolumeTile volumeTile(juce::Rectangle<float> area, bool meterLeft)
{
    const auto width = area.getWidth();
    const auto px = [width](float share) { return std::round(width * share); }; // edges on whole pixels
    const auto column = area.withTrimmedBottom(px(inset));
    const auto across = [&](float from, float to) {
        return column.withX(area.getX() + px(from)).withWidth(px(to) - px(from));
    };
    VolumeTile t;
    t.meterLeft = meterLeft;
    t.letters = width * lettersHeight;
    t.fader = column;

    t.meter = across(inset, inset + meterWidth);
    t.lamp = t.meter.removeFromTop(px(lampHeight));
    t.meter.removeFromTop(px(lampGap));
    t.numberTicks = across(tickFrom, tickTo).withY(t.meter.getY()).withBottom(t.meter.getBottom());
    t.numbers = across(numbersFrom, capFrom).withY(t.meter.getY()).withBottom(t.meter.getBottom());

    const auto capColumn = across(capFrom, capFrom + capWidth);
    const auto capHeight = (float)faderCapHeight(width);
    t.cap = capColumn.withHeight(capHeight);
    t.slot = column.withWidth(std::max(2.0f, px(slotWidth))).withX(std::round(capColumn.getCentreX() - px(slotWidth) * 0.5f));
    t.ticks = across(faderTicksFrom, 1.0f - inset).reduced(0.0f, capHeight * 0.5f);
    if (meterLeft)
        return t;
    for (const auto part : {&VolumeTile::slot, &VolumeTile::cap, &VolumeTile::ticks, &VolumeTile::lamp, &VolumeTile::meter,
                            &VolumeTile::numbers, &VolumeTile::numberTicks})
        t.*part = mirror(t.*part, area);
    return t;
}

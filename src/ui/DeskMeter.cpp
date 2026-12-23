// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "DeskMeter.h"

#include "DeskLook.h"
#include "Palette.h"
#include "Surface.h"

#include <algorithm>
#include <cmath>

namespace deskdraw
{
namespace
{
// Shares: the well's corner of its width; its inset (sideways, along); the dark between segments of a
// segment's pitch; the held line of a segment; an unlit segment's trace.
constexpr float wellCornerOfWidth = 0.12f, insetAcross = 0.12f, insetAlong = 0.01f, gapOfPitch = 0.3f,
                holdOfSegment = 0.6f, unlitAlpha = 0.16f;
constexpr float lampCornerOfHeight = 0.3f;
constexpr int faderTicks = 10;           // the steps between them
constexpr float shortTick = 0.7f;        // of a long one
constexpr float roomOfLetters = 1.1f;    // a number's line, of its letters' height
constexpr float hairline = 1.0f;
// The cap: its seat and the corners, of its width; the line and the dark round it, of its height.
constexpr float capSeat = 0.05f, capCorner = 0.1f, faceCorner = 0.06f, capLine = 0.045f, capEdgeAlpha = 0.25f;
constexpr float hoverLight = 1.12f, heldLight = 1.22f, disabledLight = 0.5f;

float lightOf(keyface::State state)
{
    switch (state)
    {
        case keyface::State::hover: return hoverLight;
        case keyface::State::pressed: return heldLight;
        case keyface::State::disabled: return disabledLight;
        case keyface::State::idle:
        case keyface::State::lit:
        case keyface::State::here: break;
    }
    return 1.0f;
}

juce::ColourGradient metal(juce::Rectangle<float> face, float light)
{
    const auto shade = [light](juce::Colour c) { return c.withMultipliedBrightness(light); };
    auto gradient = juce::ColourGradient::vertical(shade(palette::capTop), face.getY(), shade(palette::capFoot), face.getBottom());
    gradient.addColour(0.215, shade(palette::capBand));
    gradient.addColour(0.22, shade(palette::capGroove));
    gradient.addColour(0.47, shade(palette::capGrooveEnd));
    gradient.addColour(0.53, shade(palette::capBand));
    gradient.addColour(0.74, shade(palette::capBand));
    gradient.addColour(0.745, shade(palette::capFall));
    return gradient;
}

juce::Rectangle<float> segmentsOf(juce::Rectangle<float> well)
{
    return well.reduced(std::max(1.0f, std::round(well.getWidth() * insetAcross)), std::max(1.0f, std::round(well.getHeight() * insetAlong)));
}
} // namespace

Zone zoneOf(int index, int segments, const ZoneLimits& limits)
{
    constexpr float rounding = 0.01f; // dB
    const auto db = desk::meterFloorDb * (1.0f - (float)index / (float)std::max(1, segments)) + rounding;
    if (db < limits.yellow)
        return Zone::green;
    if (db < limits.orange)
        return Zone::yellow;
    return db < limits.red ? Zone::orange : Zone::red;
}

juce::Colour colourOf(Zone zone)
{
    switch (zone)
    {
        case Zone::green: return palette::meterLow;
        case Zone::yellow: return palette::meterMid;
        case Zone::orange: return palette::meterHigh;
        case Zone::red: break;
    }
    return palette::meterHot;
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
    const auto inner = segmentsOf(wellArea);
    const auto pitch = inner.getHeight() / (float)std::max(1, segments);
    // Whole pixels, the dark between two always the same: a segment gives way by one, else thin ones lose their colour.
    const auto edge = [&](int segmentsBelow) { return std::round(inner.getBottom() - pitch * (float)segmentsBelow); };
    const auto dark = std::max(1.0f, std::round(pitch * gapOfPitch));
    return {inner.getX(), edge(index + 1), inner.getWidth(), std::max(1.0f, edge(index) - edge(index + 1) - dark)};
}

void paintBar(juce::Graphics& g, juce::Rectangle<float> wellArea, int segments, int lit, int held)
{
    surface::paintWell(g, wellArea, wellArea.getWidth() * wellCornerOfWidth);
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
    g.fillRect(top.withHeight(std::max(1.0f, std::round(top.getHeight() * holdOfSegment))));
}

float yOfDb(juce::Rectangle<float> well, float db)
{
    const auto inner = segmentsOf(well);
    return inner.getY() + inner.getHeight() * juce::jlimit(0.0f, 1.0f, db / desk::meterFloorDb);
}

std::vector<int> dbMarks(float scaleHeight, float letterHeight)
{
    const auto fits = [&](int smallestStep) {
        return scaleHeight * (float)smallestStep / -desk::meterFloorDb >= letterHeight * roomOfLetters;
    };
    if (fits(6))
        return {0, 6, 12, 18, 24, 36, 48, 60};
    if (fits(12))
        return {0, 12, 24, 36, 48, 60};
    if (fits(24))
        return {0, 24, 60};
    return {0, 60};
}

void paintNumbers(juce::Graphics& g, const VolumeTile& tile)
{
    const auto line = tile.letters * roomOfLetters;
    const auto side = tile.meterLeft ? juce::Justification::centredLeft : juce::Justification::centredRight;
    g.setFont(juce::FontOptions(tile.letters));
    for (const auto db : dbMarks(tile.meter.getHeight(), tile.letters))
    {
        const auto y = yOfDb(tile.meter, -(float)db);
        g.setColour(palette::textDim);
        g.fillRect(tile.numberTicks.withY(std::round(y - hairline * 0.5f)).withHeight(hairline));
        g.setColour(palette::original);
        g.drawText(juce::String(db), tile.numbers.withY(y - line * 0.5f).withHeight(line), side, false);
    }
}

void paintClipLamp(juce::Graphics& g, juce::Rectangle<float> lamp, bool lit)
{
    const auto corner = lamp.getHeight() * lampCornerOfHeight;
    g.setColour(palette::faderSlot);
    g.fillRoundedRectangle(lamp, corner);
    g.setColour(lit ? palette::clipLit : palette::clipDark);
    g.fillRoundedRectangle(lamp.reduced(hairline), corner);
}

void paintFaderSlot(juce::Graphics& g, const VolumeTile& tile)
{
    for (int t = 0; t <= faderTicks; ++t)
    {
        const auto isLong = t % (faderTicks / 2) == 0;
        const auto y = tile.ticks.getY() + tile.ticks.getHeight() * (float)t / (float)faderTicks;
        const auto reach = std::round(tile.ticks.getWidth() * (isLong ? 1.0f : shortTick));
        const auto x = tile.meterLeft ? tile.ticks.getX() : tile.ticks.getRight() - reach;
        g.setColour(isLong ? palette::original : palette::mark);
        g.fillRect(x, std::round(y - hairline * 0.5f), reach, hairline);
    }
    const auto corner = tile.slot.getWidth() * 0.5f;
    g.setColour(palette::outline);
    g.fillRoundedRectangle(tile.slot, corner);
    g.setColour(palette::faderSlot);
    g.fillRoundedRectangle(tile.slot.reduced(hairline, 0.0f).withTrimmedBottom(hairline), corner - hairline);
}

void paintFaderCap(juce::Graphics& g, juce::Rectangle<float> cap, juce::Colour deck, keyface::State state)
{
    const auto width = cap.getWidth();
    g.setColour(palette::faderSlot);
    g.fillRoundedRectangle(cap, width * capCorner);
    const auto face = cap.reduced(std::max(hairline, std::round(width * capSeat)));
    g.setGradientFill(metal(face, lightOf(state)));
    g.fillRoundedRectangle(face, width * faceCorner);
    g.setColour(palette::inkBright.withAlpha(capEdgeAlpha));
    g.fillRect(face.withHeight(hairline));

    const auto line = std::max(2.0f, 2.0f * std::round(cap.getHeight() * capLine * 0.5f));
    g.setColour(palette::capLineSeat);
    g.fillRect(face.withSizeKeepingCentre(face.getWidth(), line + 2.0f * hairline));
    g.setColour(state == keyface::State::disabled ? palette::textDim : deck);
    g.fillRect(face.withSizeKeepingCentre(face.getWidth(), line));
}
} // namespace deskdraw

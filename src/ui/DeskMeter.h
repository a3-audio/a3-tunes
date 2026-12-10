// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <juce_graphics/juce_graphics.h>

// The a3-desk's channel meter and fader, drawn again in Tunes (a3-mixer-ui's DeskIndicatorsUi paintBar,
// DeskLook paintFaderSlot and paintFaderCap; that app is its own program, so the drawing is rebuilt here,
// not shared). Pure drawing: what is painted follows from the rectangles and the values given, so a test
// can look at the pixels. Sizes are shares of the rectangles.
namespace deskdraw
{
// The meter's zones bottom up, as the desk's LEDs: green, yellow, orange, red.
enum class Zone
{
    green,
    yellow,
    orange,
    red
};
// Segment `index` of `segments` (0 at the bottom).
Zone zoneOf(int index, int segments);
juce::Colour colourOf(Zone);

// A level (linear, 1 = 0 dBFS) as lit segments, on desk::meterShare's dB scale; at least one segment
// lit for any level above the floor.
int segmentsLit(float level, int segments);

// One meter: a black well, thin segments across it bottom up, lit in their zone's colour, unlit as a
// trace of it; the held peak as a line atop its segment (`held` <= `lit`: none).
void paintBar(juce::Graphics&, juce::Rectangle<float> well, int segments, int lit, int held);
// Where segment `index` lies in a well (for the pixel tests: its middle is its colour).
juce::Rectangle<float> segmentArea(juce::Rectangle<float> well, int segments, int index);

// The fader's slot: tick marks at the edges of `bounds`, a thin dark slot down its middle.
void paintFaderSlot(juce::Graphics&, juce::Rectangle<float> bounds);
// The fader's cap: a grey body in a gradient, the channel's colour as its line across the middle.
void paintFaderCap(juce::Graphics&, juce::Rectangle<float> cap, juce::Colour channel);
} // namespace deskdraw

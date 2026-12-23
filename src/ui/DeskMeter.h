// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "KeyFace.h"
#include "VolumeTile.h"

#include <juce_graphics/juce_graphics.h>

#include <vector>

// The a3-desk's channel meter and a fader, drawn in Tunes (a3-mixer-ui's DeskIndicatorsUi paintBar; that app is
// its own program, so the drawing is rebuilt here, not shared). Pure drawing: what is painted follows from the
// rectangles and the values given, so a test can look at the pixels. Sizes are shares of the rectangles.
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
// Where each zone begins, in dBFS.
struct ZoneLimits
{
    float yellow, orange, red;
};
inline constexpr ZoneLimits roundLimits{-24.0f, -12.0f, -6.0f}; // they stand at numbers of the scale
inline constexpr ZoneLimits deskLimits{-25.2f, -15.6f, -7.2f};  // the a3-desk's LED table
inline constexpr ZoneLimits meterLimits = roundLimits;     // the one Tunes uses, on every meter

// Segment `index` of `segments` (0 at the bottom): the zone its lower edge is in.
Zone zoneOf(int index, int segments, const ZoneLimits& = meterLimits);
juce::Colour colourOf(Zone);

// A level (linear, 1 = 0 dBFS) as lit segments, on desk::meterShare's dB scale; at least one segment
// lit for any level above the floor.
int segmentsLit(float level, int segments);

// One meter: a black well, thin segments across it bottom up, lit in their zone's colour, unlit as a
// trace of it; the held peak as a line atop its segment (`held` <= `lit`: none).
void paintBar(juce::Graphics&, juce::Rectangle<float> well, int segments, int lit, int held);
// Where segment `index` lies in a well (for the pixel tests: its middle is its colour).
juce::Rectangle<float> segmentArea(juce::Rectangle<float> well, int segments, int index);

// The height of a level in a well: 0 dBFS at the top of its segments, desk::meterFloorDb at the bottom.
float yOfDb(juce::Rectangle<float> well, float db);

// The dB numbers that stand beside a scale this high without touching: 0 6 12 18 24 36 48 60 (below 0 dBFS, the
// minus left out), fewer on a short one.
std::vector<int> dbMarks(float scaleHeight, float letterHeight);
void paintNumbers(juce::Graphics&, const VolumeTile&);
void paintClipLamp(juce::Graphics&, juce::Rectangle<float> lamp, bool lit);

// The fader's slot and its ticks, on the side away from the meter: the two scales cannot be mixed up.
void paintFaderSlot(juce::Graphics&, const VolumeTile&);
// The fader's cap: brushed metal in a dark seat, the deck's colour as the line that marks the position.
void paintFaderCap(juce::Graphics&, juce::Rectangle<float> cap, juce::Colour deck, keyface::State);
} // namespace deskdraw

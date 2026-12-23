// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <juce_graphics/juce_graphics.h>

// Where the parts of a channel's volume tile stand (under its caption): the meter with its clip lamp at the outer
// edge, its numbers beside it, the fader at the inner edge, so both decks' faders are neighbours. Pure; widths are
// shares of the tile's width.
struct VolumeTile
{
    juce::Rectangle<float> fader;   // the slider: the tile's whole width, so the hand need not aim at the cap
    juce::Rectangle<float> slot;    // the dark slot, over the fader's whole height
    juce::Rectangle<float> cap;     // the cap at the top of its travel
    juce::Rectangle<float> ticks;   // over the travel of the cap's line
    juce::Rectangle<float> lamp, meter;
    juce::Rectangle<float> numbers; // the numbers' column; `numberTicks`: the short lines between it and the meter
    juce::Rectangle<float> numberTicks;
    float letters = 0.0f;
    bool meterLeft = true;
};

// `meterLeft`: deck A's; deck B's is its mirror image.
VolumeTile volumeTile(juce::Rectangle<float> area, bool meterLeft);
// The cap's height in a tile this wide: even, so its line stands on whole pixels.
int faderCapHeight(float tileWidth);

// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "StripModel.h"

#include <juce_graphics/juce_graphics.h>

#include <vector>

// A cue's marker on a waveform, the one look wherever a cue is drawn (the deck's whole-track overview, the
// zoomed strip's label strip, the CUE page): as on a CDJ-3000, a line at the cue's time and, at its top, a
// small flag in the cue's colour carrying the pad letter. Sizes are shares of the flag's height, which the
// caller takes from its own strip.
//
// The crowding rule (layout): flags are placed in time order, each on the first row (from the top) where it
// clears the last flag of that row; with no row free it is pushed right, beside the row that ends first. So
// no flag lies over another's letter; the line stays at the cue's time. A flag that would leave the band at
// the right hangs to the left of its line. A cue's name follows its letter inside the flag only where the
// room up to the next flag of its row holds it.
namespace cueflag
{
constexpr int maxRows = 2;
constexpr float letterWidthShare = 0.9f; // a flag holding one letter, of its height: about square, never a hairline
constexpr float gapShare = 0.12f;        // the least space between two flags of a row
constexpr float lineShare = 0.1f;        // the line's width
constexpr float lineAlpha = 0.75f;       // the line: under the flag's full colour, so the playhead stays the brightest line
constexpr float fontShare = 0.78f;       // the letter's height
constexpr float padShare = 0.22f;        // either side of a text inside the flag

struct Mark
{
    float x = 0.0f;      // the cue's time, as an x in the band's coordinates
    juce::String label;  // the pad letter (A..H), maybe with a sign after it; "CUE" for a memory cue
    juce::Colour colour;
    juce::String name;   // shown after the label only where there is room
};

struct Placed
{
    juce::Rectangle<float> box; // the flag: label and (when named) name inside
    float lineX = 0.0f;         // the cue's own x: the line
    int row = 0;
    bool named = false;
};

// A cue flag of the strip model (stripFlags) as a mark at `x`: its letter, its colour (a memory cue the
// selection's orange), its name.
Mark markOf(const StripFlag&, float x);

// Where each mark's flag goes, in the order of `marks`. `band` is the room the flags may take (its top row
// first); `flagHeight` one row's height. The band holds floor(height / flagHeight) rows, 1 to maxRows.
std::vector<Placed> layout(const std::vector<Mark>& marks, juce::Rectangle<float> band, float flagHeight);

// The ink for a text on `fill`: the dark background or the light text colour, whichever contrasts more
// (WCAG's contrast ratio), so a letter reads on every cue colour, light or dark. The pads use it too.
juce::Colour inkOn(juce::Colour fill);

juce::FontOptions font(float flagHeight);

// The line from lineTop to lineBottom at the cue's x, then the flag with its label (and name).
void paint(juce::Graphics&, const Mark&, const Placed&, float lineTop, float lineBottom);
// Every mark: all lines first, then all flags, so no cue's line runs through another cue's letter.
void paintAll(juce::Graphics&, const std::vector<Mark>&, const std::vector<Placed>&, float lineTop, float lineBottom);
// The line alone.
void paintLine(juce::Graphics&, const Mark&, const Placed&, float lineTop, float lineBottom);
// The flags only (a strip that draws its lines elsewhere, under its blocks).
void paintFlag(juce::Graphics&, const Mark&, const Placed&);
} // namespace cueflag

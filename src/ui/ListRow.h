// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
// How a row of any list looks: its ground says its state, from edge to edge, and nothing else does (no outline, no
// inset, no colour). Every list stands on the same dark ground, so the steps look the same everywhere.
#pragma once

#include <juce_graphics/juce_graphics.h>

namespace listrow
{
struct State
{
    bool selected = false;
    bool hover = false;
    bool enabled = true; // false: what the row names is not there
    bool odd = false;    // every other row of a wide table, a shade lighter
};

struct Face
{
    juce::Colour ground;
    juce::Colour ink;
    juce::Colour sideInk; // counts, captions, times
};

Face faceOf(const State&);

inline Face faceOf(bool selected, bool hover = false, bool enabled = true, bool odd = false)
{
    return faceOf(State{selected, hover, enabled, odd});
}
} // namespace listrow

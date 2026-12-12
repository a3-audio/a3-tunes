// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "HotCues.h"
#include "LoopModel.h"

#include <juce_graphics/juce_graphics.h>

#include <vector>

// A loop as every strip draws it (plan tunes-loops-plan, slice 4): a filled band along the top between its in
// and its out, a line at each edge down through the lanes, and, while it runs, a faint veil between them. Never
// the 3D event bar's look (a translucent box in one lane with an icon): a loop spans every lane and has edges.
struct ShownLoop
{
    double in = 0.0, out = 0.0;
    juce::Colour colour;
    bool running = false;
};

namespace loopband
{
// Shares of the area the loop spans (no pixel sizes).
constexpr float bandShare = 0.12f;     // the band's height, of the area's
constexpr float edgeShare = 0.01f;     // an edge's width, of the area's height (at least one pixel)
constexpr float veilAlpha = 0.16f;     // the running loop's veil
constexpr float idleAlpha = 0.55f;     // a loop that does not run: its band and edges dimmed

// `span`: from the loop's in to its out across the lanes' height (clipped by the caller).
void paint(juce::Graphics&, juce::Rectangle<float> span, const ShownLoop&, bool inStart = true, bool inEnd = true);
// The band's rectangle inside `span`.
juce::Rectangle<float> bandOf(juce::Rectangle<float> span);
} // namespace loopband

namespace cueloops
{
// What the strips draw: each pad's loop in its cue's colour, and the current loop when it is a memory loop (in the
// loop colour); the running one marked.
std::vector<ShownLoop> shown(const HotCues&, const LoopModel&);
// A file's loops as they are, before the window's models take over (all in the loop colour, none running).
std::vector<ShownLoop> shown(const std::vector<a3t::Loop>&);
} // namespace cueloops

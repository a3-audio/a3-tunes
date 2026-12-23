// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
// The window's two materials, painted: raised (a key, a tile) and sunken (a well, for what is read or typed into).
// The controls that paint themselves and TunesLook share these.
#pragma once

#include "KeyFace.h"

namespace surface
{
// A key's corner, a share of its height; never more than half its shorter side.
float keyCorner(juce::Rectangle<float> key);
// Round corners inside each other run parallel: a tile's is its keys' and the gap round them, a frame's its tiles' and
// what lies between.
float tileCorner(float keyHeight, float gap);
float frameCorner(float tileCorner, float gap, float border);

// `bounds` holds the key and the hairline seat round it.
void paintKey(juce::Graphics&, juce::Rectangle<float> bounds, const keyface::Face&);
// With a corner of its own: a part of a larger control (the lit half of S|O).
void paintKey(juce::Graphics&, juce::Rectangle<float> bounds, const keyface::Face&, float corner);
// `bounds` holds the well and the light lip under it.
void paintWell(juce::Graphics&, juce::Rectangle<float> bounds, float corner);
void paintTile(juce::Graphics&, juce::Rectangle<float> bounds, float corner);
} // namespace surface

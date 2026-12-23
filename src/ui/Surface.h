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

// `bounds` holds the key and the hairline seat round it.
void paintKey(juce::Graphics&, juce::Rectangle<float> bounds, const keyface::Face&);
// `bounds` holds the well and the light lip under it.
void paintWell(juce::Graphics&, juce::Rectangle<float> bounds, float corner);
void paintTile(juce::Graphics&, juce::Rectangle<float> bounds, float corner);
} // namespace surface

// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
// How far apart two colours look: CIEDE2000 (the difference a human sees, 1 is just noticeable, about 20
// is "another colour") and WCAG 2's contrast ratio (1..21, the lightness step a text or a mark needs).
// Colours are 0xAARRGGBB, sRGB, taken as opaque.
#pragma once

#include <juce_core/juce_core.h>

namespace colourdiff
{
// sRGB 0..255 channel to linear light.
double linear(int channel);
// WCAG 2 relative luminance, 0..1.
double luminance(juce::uint32 argb);
double contrastRatio(juce::uint32 a, juce::uint32 b);

struct Lab
{
    double l = 0.0, a = 0.0, b = 0.0;
};
// CIE L*a*b* under D65.
Lab lab(juce::uint32 argb);
double ciede2000(juce::uint32 a, juce::uint32 b);
} // namespace colourdiff

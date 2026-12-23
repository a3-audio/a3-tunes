// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <juce_core/juce_core.h>

// The ambisonic orders an output can be decoded at (Settings, OUTPUT, Ambisonic). An order n is the bus's
// first (n+1)^2 ACN channels; 3 is what the layouts are designed for and the most the bus carries.
namespace ambisonic
{
constexpr int lowestOrder = 1, highestOrder = 3;

constexpr bool offered(int order) { return order >= lowestOrder && order <= highestOrder; }
constexpr int channelsOf(int order) { return (order + 1) * (order + 1); }

inline juce::String orderName(int order)
{
    return juce::String(order) + (order == 1 ? "st" : order == 2 ? "nd" : order == 3 ? "rd" : "th") + " order";
}
// "3rd order (16 channels)"
inline juce::String describe(int order)
{
    return orderName(order) + " (" + juce::String(channelsOf(order)) + " channels)";
}
} // namespace ambisonic

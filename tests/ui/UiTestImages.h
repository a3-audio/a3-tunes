// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
// Pixel checks for the paint tests: a test that never looked at a pixel proves nothing.
#pragma once

#include <juce_graphics/juce_graphics.h>

#include <set>

namespace uitest
{
inline int distinctColours(const juce::Image& image, juce::Rectangle<int> area)
{
    std::set<juce::uint32> colours;
    const juce::Image::BitmapData pixels(image, juce::Image::BitmapData::readOnly);
    area = area.getIntersection(image.getBounds());
    for (int y = area.getY(); y < area.getBottom(); ++y)
        for (int x = area.getX(); x < area.getRight(); ++x)
            colours.insert(pixels.getPixelColour(x, y).getARGB());
    return (int)colours.size();
}

inline int distinctColours(const juce::Image& image)
{
    return distinctColours(image, image.getBounds());
}

// Pixels in `area` that differ from `background` by more than a rounding step.
inline int pixelsUnlike(const juce::Image& image, juce::Rectangle<int> area, juce::Colour background)
{
    const juce::Image::BitmapData pixels(image, juce::Image::BitmapData::readOnly);
    area = area.getIntersection(image.getBounds());
    int count = 0;
    for (int y = area.getY(); y < area.getBottom(); ++y)
        for (int x = area.getX(); x < area.getRight(); ++x)
        {
            const auto c = pixels.getPixelColour(x, y);
            const auto diff = std::abs(c.getRed() - background.getRed()) + std::abs(c.getGreen() - background.getGreen())
                              + std::abs(c.getBlue() - background.getBlue());
            if (diff > 6)
                ++count;
        }
    return count;
}
} // namespace uitest

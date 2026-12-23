// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "Surface.h"

#include "Palette.h"

#include <algorithm>
#include <cmath>

namespace surface
{
namespace
{
constexpr float cornerShare = 0.15f;
constexpr float hairline = 1.0f;

void fillDownwards(juce::Graphics& g, juce::Rectangle<float> area, float corner, juce::Colour top, juce::Colour bottom)
{
    g.setGradientFill(juce::ColourGradient::vertical(top, area.getY(), bottom, area.getBottom()));
    g.fillRoundedRectangle(area, corner);
}

// How far from its end a round corner of radius `corner` is still less than a hairline away from the straight edge.
float edgeInset(float corner)
{
    constexpr float depth = 0.7f; // of a pixel
    const auto rise = std::max(0.0f, corner - depth);
    return std::max(corner * 0.5f, corner - std::sqrt(corner * corner - rise * rise));
}

// A line along the straight part of the upper or lower edge, between the round corners.
void paintEdge(juce::Graphics& g, juce::Rectangle<float> face, float corner, bool upper, juce::Colour colour)
{
    if (colour.isTransparent())
        return;
    auto line = face.reduced(edgeInset(corner), 0.0f);
    g.setColour(colour);
    g.fillRect(upper ? line.removeFromTop(hairline) : line.removeFromBottom(hairline));
}
} // namespace

float keyCorner(juce::Rectangle<float> key)
{
    return std::min(key.getHeight() * cornerShare, std::min(key.getWidth(), key.getHeight()) * 0.5f);
}

float tileCorner(float keyHeight, float gap)
{
    return keyHeight * cornerShare + gap;
}

float frameCorner(float tile, float gap, float border)
{
    return tile + gap + border;
}

void paintKey(juce::Graphics& g, juce::Rectangle<float> bounds, const keyface::Face& face)
{
    paintKey(g, bounds, face, keyCorner(bounds));
}

void paintKey(juce::Graphics& g, juce::Rectangle<float> bounds, const keyface::Face& face, float corner)
{
    const auto inner = bounds.reduced(hairline);
    const auto innerCorner = std::max(0.0f, corner - hairline);
    if (!face.seat.isTransparent())
    {
        g.setColour(face.seat);
        g.fillRoundedRectangle(bounds, corner);
    }
    fillDownwards(g, inner, innerCorner, face.top.withMultipliedAlpha(face.alpha), face.bottom.withMultipliedAlpha(face.alpha));
    paintEdge(g, inner, innerCorner, true, face.topEdge);
    paintEdge(g, inner, innerCorner, false, face.bottomEdge);
}

void paintWell(juce::Graphics& g, juce::Rectangle<float> bounds, float corner)
{
    g.setColour(palette::wellLip);
    g.fillRoundedRectangle(bounds, corner);
    const auto well = bounds.withTrimmedBottom(hairline);
    g.setColour(palette::well);
    g.fillRoundedRectangle(well, corner);
    paintEdge(g, well, corner, true, juce::Colours::black);
}

void paintTile(juce::Graphics& g, juce::Rectangle<float> bounds, float corner)
{
    g.setColour(palette::seat);
    g.fillRoundedRectangle(bounds, corner);
    const auto inner = bounds.reduced(hairline);
    const auto innerCorner = std::max(0.0f, corner - hairline);
    fillDownwards(g, inner, innerCorner, palette::panelTop, palette::panelBottom);
    paintEdge(g, inner, innerCorner, true, palette::panelEdge);
}
} // namespace surface

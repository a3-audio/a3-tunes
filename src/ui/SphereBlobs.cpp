// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "SphereBlobs.h"

#include "Palette.h"

#include <SphereView.h>

#include <algorithm>

namespace
{
// Shares of the sphere's radius (the sphere's own dot is 0.07), and of the dot.
constexpr float dotShare = 0.07f;
constexpr float deckRingShare = 1.5f, selectedRingShare = 2.0f, pairEndShare = 0.6f;
constexpr float ringStrokeShare = 0.3f, pairLineAlpha = 0.5f;
// Of this component's height.
constexpr float legendShare = 0.09f;
// A deck's own sphere: its rim in the deck's colour, of the dot's stroke.
constexpr float rimStrokeScale = 1.5f;

float strokeOf(float dot)
{
    return std::max(2.0f, dot * ringStrokeShare);
}
} // namespace

SphereBlobs::SphereBlobs(const SphereView& view, int deck) : sphere(view), ownDeck(deck)
{
    setInterceptsMouseClicks(false, false);
}

juce::Colour SphereBlobs::deckColour(int deck)
{
    return deck == 0 ? palette::deckA : palette::deckB;
}

void SphereBlobs::setBlobs(std::vector<dualview::Blob> newBlobs)
{
    const auto before = selected >= 0 ? std::optional<std::pair<int, int>>{{blobs[(size_t)selected].deck, blobs[(size_t)selected].stem}}
                                      : std::nullopt;
    blobs = std::move(newBlobs);
    selected = -1;
    if (before)
        setSelected(before->first, before->second);
    repaint();
}

void SphereBlobs::setSelected(int deck, int stem)
{
    selected = -1;
    for (size_t i = 0; i < blobs.size(); ++i)
        if (blobs[i].deck == deck && blobs[i].stem == stem)
            selected = (int)i;
    repaint();
}

// The sphere sits under this component: its geometry is in the sphere's coordinates.
float SphereBlobs::sphereRadius() const
{
    return sphere.pointOf(0.0, 0.0).getDistanceFrom(sphere.sphereArea().getCentre());
}

juce::Point<float> SphereBlobs::blobPoint(int index) const
{
    const auto& direction = blobs[(size_t)index].direction;
    return sphere.pointOf(direction.azimuth, direction.elevation) + (sphere.getPosition() - getPosition()).toFloat();
}

float SphereBlobs::ringRadius() const
{
    return sphereRadius() * dotShare * deckRingShare;
}

juce::Rectangle<int> SphereBlobs::legendArea(int deck) const
{
    if (ownDeck >= 0 && deck != ownDeck)
        return {};
    const auto side = juce::roundToInt((float)getHeight() * legendShare);
    const auto area = getLocalBounds().withHeight(side);
    return deck == 0 ? area.withWidth(side) : area.withLeft(area.getRight() - side);
}

void SphereBlobs::paint(juce::Graphics& g)
{
    if (ownDeck < 0 || !sphere.domeShown())
        paintBlobs(g);
    paintLegend(g);
}

void SphereBlobs::paintBlobs(juce::Graphics& g) const
{
    const auto dot = sphereRadius() * dotShare;
    for (size_t i = 0; i < blobs.size(); ++i)
    {
        const auto& blob = blobs[i];
        const auto colour = palette::stem(blob.stem);
        const auto at = blobPoint((int)i);
        const auto ends = dualview::pairEnds(blob.direction);
        const auto offset = (sphere.getPosition() - getPosition()).toFloat();
        const auto left = sphere.pointOf(ends.left.azimuth, ends.left.elevation) + offset;
        const auto right = sphere.pointOf(ends.right.azimuth, ends.right.elevation) + offset;
        const auto stroke = std::max(1.0f, dot * 0.25f);
        g.setColour(colour.withMultipliedAlpha(pairLineAlpha));
        g.drawLine({left, at}, stroke);
        g.drawLine({at, right}, stroke);
        const auto end = dot * pairEndShare;
        g.setColour(colour);
        for (const auto side : {left, right})
            g.fillEllipse(juce::Rectangle<float>(2.0f * end, 2.0f * end).withCentre(side));
        g.fillEllipse(juce::Rectangle<float>(2.0f * dot, 2.0f * dot).withCentre(at));

        if (ownDeck >= 0)
            continue; // a deck's own sphere: its rim says whose blobs they are, the selection ring stays the only orange one
        const auto ring = dot * deckRingShare;
        g.setColour(deckColour(blob.deck));
        g.drawEllipse(juce::Rectangle<float>(2.0f * ring, 2.0f * ring).withCentre(at), strokeOf(dot));
    }
    if (selected >= 0)
    {
        const auto ring = dot * selectedRingShare;
        g.setColour(palette::selected);
        g.drawEllipse(juce::Rectangle<float>(2.0f * ring, 2.0f * ring).withCentre(blobPoint(selected)), strokeOf(dot));
    }
    if (ownDeck >= 0)
    {
        const auto rim = sphere.sphereArea() + (sphere.getPosition() - getPosition()).toFloat();
        const auto stroke = strokeOf(dot) * rimStrokeScale;
        g.setColour(deckColour(ownDeck));
        g.drawEllipse(rim.reduced(stroke / 2.0f), stroke);
    }
}

void SphereBlobs::paintLegend(juce::Graphics& g) const
{
    for (int deck = 0; deck < dualview::decks; ++deck)
    {
        const auto area = legendArea(deck);
        if (area.isEmpty())
            continue;
        g.setColour(deckColour(deck));
        g.setFont(juce::FontOptions((float)area.getHeight() * 0.9f, juce::Font::bold));
        g.drawText(deck == 0 ? "A" : "B", area, juce::Justification::centred, false);
    }
}

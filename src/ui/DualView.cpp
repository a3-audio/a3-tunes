// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "DualView.h"

#include <StemDirections.h>

#include <algorithm>
#include <cmath>
#include <limits>

namespace dualview
{
namespace
{
int shareOf(int whole, float share)
{
    return juce::roundToInt((float)whole * share);
}

// One deck's column: header and pad rows across its top; at its bottom (DECKS) its tempo row, its row of
// 3D event keys over it and the overview over those; the strip between them with the stems' controls at its left.
void layDeck(Layout& l, int deck, int line, int gap, bool withShots, float controlsShare)
{
    auto column = l.deck[deck];
    l.header[deck] = column.removeFromTop(juce::roundToInt((float)line * deckHeaderLines));
    l.pads[deck] = column.removeFromTop(juce::roundToInt((float)line * hotCuePadLines));
    column.removeFromTop(gap);
    if (withShots)
    {
        l.tempo[deck] = column.removeFromBottom(juce::roundToInt((float)line * deckTempoLines));
        column.removeFromBottom(gap);
        l.shots[deck] = column.removeFromBottom(juce::roundToInt((float)line * deckShotLines));
        column.removeFromBottom(gap);
    }
    l.overview[deck] = column.removeFromBottom(shareOf(column.getHeight(), overviewShare));
    column.removeFromBottom(gap);
    l.laneControls[deck] = column.removeFromLeft(shareOf(l.deck[deck].getWidth(), controlsShare));
    l.strip[deck] = column;
}

// The decks' columns and the middle between them; the decks laid out, the middle left to the caller.
Layout layoutColumns(juce::Rectangle<int> page, int lineHeight, bool withShots, float controlsShare)
{
    Layout l;
    const auto gap = juce::roundToInt((float)lineHeight * pageGapLines);
    auto rest = page;
    const auto middleWidth = shareOf(page.getWidth(), middleWidthShare);
    const auto deckWidth = (page.getWidth() - middleWidth) / 2;
    l.deck[0] = rest.removeFromLeft(deckWidth);
    l.deck[1] = rest.removeFromRight(deckWidth);
    l.middle = rest;
    // A gap either side of the middle, so the strips never touch the spheres or the desk.
    // Half a gap at the page's edges, so a header does not sit on the window's frame.
    l.deck[0] = l.deck[0].withTrimmedLeft(gap / 2).withTrimmedRight(gap);
    l.deck[1] = l.deck[1].withTrimmedLeft(gap).withTrimmedRight(gap / 2);
    for (int d = 0; d < decks; ++d)
        layDeck(l, d, lineHeight, gap, withShots, controlsShare);
    return l;
}

// The desk's two channels side by side in `area`, the gap between them.
void layDesk(Layout& l, juce::Rectangle<int> area, int gap)
{
    const auto width = (area.getWidth() - gap) / 2;
    l.deskChannel[0] = area.withWidth(width);
    l.deskChannel[1] = area.withLeft(area.getRight() - width);
    l.mixer = l.deskChannel[0].getUnion(l.deskChannel[1]);
}

// DECKS: the decks' columns; in the middle the two spheres side by side at the top, each deck's channel
// of the desk under its sphere and as wide.
Layout layoutDecks(juce::Rectangle<int> page, int lineHeight)
{
    auto l = layoutColumns(page, lineHeight, true, laneControlsShare);
    const auto gap = juce::roundToInt((float)lineHeight * pageGapLines);
    auto column = l.middle;
    const auto half = (column.getWidth() - gap) / 2;
    const auto side = std::min(half, shareOf(page.getHeight(), sphereSlotShare));
    auto slot = column.removeFromTop(side);
    const auto pairLeft = slot.getX() + (slot.getWidth() - 2 * side - gap) / 2;
    l.sphere[0] = {pairLeft, slot.getY(), side, side};
    l.sphere[1] = {pairLeft + side + gap, slot.getY(), side, side};
    column.removeFromTop(gap);
    for (int d = 0; d < decks; ++d)
        l.deskChannel[d] = column.withX(l.sphere[d].getX()).withWidth(side);
    l.mixer = l.deskChannel[0].getUnion(l.deskChannel[1]);
    return l;
}

// SPLIT: the decks in a band across the top, the browser under it. The band is too short for spheres
// over the desk: the two spheres one over the other at the middle's left, the desk beside them with the
// band's whole height.
Layout layoutSplit(juce::Rectangle<int> page, int lineHeight)
{
    const auto gap = juce::roundToInt((float)lineHeight * pageGapLines);
    auto rest = page;
    auto l = layoutColumns(rest.removeFromTop(shareOf(page.getHeight(), splitDeckShare)), lineHeight, false,
                           splitLaneControlsShare);
    auto middle = l.middle;
    const auto side = std::min((middle.getHeight() - gap) / 2, shareOf(middle.getWidth(), splitSphereWidthShare));
    auto spheres = middle.removeFromLeft(side);
    l.sphere[0] = spheres.removeFromTop(side);
    spheres.removeFromTop(gap);
    l.sphere[1] = spheres.removeFromTop(side);
    layDesk(l, middle.withTrimmedLeft(gap), gap);
    l.browser = rest.withTrimmedTop(gap).reduced(gap / 2, 0);
    return l;
}

// BROWSE: half the page a deck, each its header, pads and overview; the browser under them.
Layout layoutBrowse(juce::Rectangle<int> page, int lineHeight)
{
    Layout l;
    const auto gap = juce::roundToInt((float)lineHeight * pageGapLines);
    auto rest = page;
    auto band = rest.removeFromTop(juce::roundToInt((float)lineHeight * (deckHeaderLines + hotCuePadLines)) + gap
                                   + shareOf(page.getHeight(), browseOverviewShare));
    const auto deckWidth = band.getWidth() / 2;
    l.deck[0] = band.removeFromLeft(deckWidth).withTrimmedLeft(gap / 2).withTrimmedRight(gap / 2);
    l.deck[1] = band.withTrimmedLeft(gap / 2).withTrimmedRight(gap / 2);
    for (int d = 0; d < decks; ++d)
    {
        auto column = l.deck[d];
        l.header[d] = column.removeFromTop(juce::roundToInt((float)lineHeight * deckHeaderLines));
        l.pads[d] = column.removeFromTop(juce::roundToInt((float)lineHeight * hotCuePadLines));
        column.removeFromTop(gap);
        l.overview[d] = column;
    }
    l.browser = rest.withTrimmedTop(gap).reduced(gap / 2, 0);
    return l;
}
} // namespace

int deckAt(const Layout& l, juce::Point<int> point)
{
    for (int d = 0; d < decks; ++d)
        if (l.deck[d].contains(point))
            return d;
    return -1;
}

Layout layoutFor(juce::Rectangle<int> page, int lineHeight, PlayLayout layout)
{
    switch (layout)
    {
        case PlayLayout::split: return layoutSplit(page, lineHeight);
        case PlayLayout::browse: return layoutBrowse(page, lineHeight);
        case PlayLayout::decks: break;
    }
    return layoutDecks(page, lineHeight);
}

std::vector<Blob> blobsFor(const DeckInput& input, int deck)
{
    std::vector<Blob> blobs;
    if (input.events == nullptr || input.stemCount <= 0)
        return blobs;
    const auto directions = input.played.empty()
                                ? directionsAt(*input.events, input.stemCount,
                                               input.beat.value_or(std::numeric_limits<double>::lowest()))
                                : input.played;
    const auto shown = std::min((size_t)input.stemCount, directions.size());
    for (size_t stem = 0; stem < shown; ++stem)
        blobs.push_back({deck, (int)stem, directions[stem]});
    return blobs;
}

std::vector<Blob> blobsFor(const std::array<DeckInput, decks>& inputs)
{
    std::vector<Blob> blobs;
    for (int deck = 0; deck < decks; ++deck)
    {
        const auto own = blobsFor(inputs[(size_t)deck], deck);
        blobs.insert(blobs.end(), own.begin(), own.end());
    }
    return blobs;
}

namespace
{
struct Vector
{
    double x, y, z; // x front, y left, z up
};

double radians(double degrees)
{
    return degrees * juce::MathConstants<double>::pi / 180.0;
}

double degrees(double radiansValue)
{
    return radiansValue * 180.0 / juce::MathConstants<double>::pi;
}

Vector rotate(const Vector& v, double azimuth, double elevation)
{
    const auto ce = std::cos(elevation), se = std::sin(elevation), ca = std::cos(azimuth), sa = std::sin(azimuth);
    const Vector pitched{v.x * ce - v.z * se, v.y, v.x * se + v.z * ce};
    return {pitched.x * ca - pitched.y * sa, pitched.x * sa + pitched.y * ca, pitched.z};
}

Point end(const StemDirection& pose, double side)
{
    const auto half = radians(pose.width) / 2.0 * side;
    const auto v = rotate({std::cos(half), std::sin(half), 0.0}, radians(pose.azimuth), radians(pose.elevation));
    return {degrees(std::atan2(v.y, v.x)), degrees(std::asin(juce::jlimit(-1.0, 1.0, v.z)))};
}
} // namespace

PairEnds pairEnds(const StemDirection& pose)
{
    return {end(pose, 1.0), end(pose, -1.0)};
}
} // namespace dualview

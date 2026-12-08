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

// One deck's column: header and pad rows across its top, the overview under the strip.
void layDeck(Layout& l, int deck, int line, int gap)
{
    auto column = l.deck[deck];
    l.header[deck] = column.removeFromTop(juce::roundToInt((float)line * deckHeaderLines));
    l.pads[deck] = column.removeFromTop(juce::roundToInt((float)line * hotCuePadLines));
    column.removeFromTop(gap);
    l.overview[deck] = column.removeFromBottom(shareOf(column.getHeight(), overviewShare));
    column.removeFromBottom(gap);
    l.strip[deck] = column;
}

// DECKS: the decks' columns, the sphere and the desk over the whole of `page`.
Layout layoutDecks(juce::Rectangle<int> page, int lineHeight)
{
    Layout l;
    const auto gap = juce::roundToInt((float)lineHeight * pageGapLines);
    auto rest = page;
    const auto middleWidth = shareOf(page.getWidth(), middleWidthShare);
    const auto deckWidth = (page.getWidth() - middleWidth) / 2;
    l.deck[0] = rest.removeFromLeft(deckWidth);
    l.deck[1] = rest.removeFromRight(deckWidth);
    l.middle = rest;
    // A gap either side of the middle, so the strips never touch the sphere or the desk.
    // Half a gap at the page's edges, so a header does not sit on the window's frame.
    l.deck[0] = l.deck[0].withTrimmedLeft(gap / 2).withTrimmedRight(gap);
    l.deck[1] = l.deck[1].withTrimmedLeft(gap).withTrimmedRight(gap / 2);
    for (int d = 0; d < decks; ++d)
        layDeck(l, d, lineHeight, gap);

    auto column = l.middle;
    auto slot = column.removeFromTop(shareOf(page.getHeight(), sphereSlotShare));
    const auto side = std::min(slot.getWidth(), slot.getHeight());
    l.sphere = slot.withSizeKeepingCentre(side, side);
    l.mixer = column.withTrimmedTop(gap);
    return l;
}

// SPLIT: the DECKS layout in a band across the top, the browser under it.
Layout layoutSplit(juce::Rectangle<int> page, int lineHeight)
{
    const auto gap = juce::roundToInt((float)lineHeight * pageGapLines);
    auto rest = page;
    auto l = layoutDecks(rest.removeFromTop(shareOf(page.getHeight(), splitDeckShare)), lineHeight);
    // The band is too short for the sphere over the desk: the sphere at the middle's left, the desk
    // beside it with the band's whole height.
    auto middle = l.middle;
    const auto side = std::min(middle.getHeight(), shareOf(middle.getWidth(), splitSphereWidthShare));
    l.sphere = middle.removeFromLeft(side).withSizeKeepingCentre(side, side);
    l.mixer = middle.withTrimmedLeft(gap);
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

std::vector<Blob> blobsFor(const std::array<DeckInput, decks>& inputs)
{
    std::vector<Blob> blobs;
    for (int deck = 0; deck < decks; ++deck)
    {
        const auto& input = inputs[(size_t)deck];
        if (input.events == nullptr || input.stemCount <= 0)
            continue;
        const auto directions = input.played.empty()
                                    ? directionsAt(*input.events, input.stemCount,
                                                   input.beat.value_or(std::numeric_limits<double>::lowest()))
                                    : input.played;
        const auto shown = std::min((size_t)input.stemCount, directions.size());
        for (size_t stem = 0; stem < shown; ++stem)
            blobs.push_back({deck, (int)stem, directions[stem]});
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

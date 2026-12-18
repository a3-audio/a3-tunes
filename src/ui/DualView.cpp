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
using Rect = juce::Rectangle<int>;

int shareOf(int whole, float share)
{
    return juce::roundToInt((float)whole * share);
}

int linesOf(int line, float lines)
{
    return juce::roundToInt((float)line * lines);
}

// The rows of a deck's column that do not stretch, with the gaps between them and the lanes: what the frame
// needs besides its lanes.
int tileHeightOf(int keyHeight, int gap, int rows)
{
    return rows * keyHeight + (rows + 1) * gap;
}

int fixedColumnHeight(int line, int gap)
{
    return linesOf(line, titleLines) + linesOf(line, overviewLines)
           + tileHeightOf(linesOf(line, keyLines), gap, tileRows) + 3 * gap;
}

// A key's width: four tiles and the gaps between them fill the column, a tile holds two keys and its gaps.
int keyWidthOf(int columnWidth, int gap)
{
    const auto tile = (columnWidth - 3 * gap) / 4;
    return std::max(1, (tile - 3 * gap) / tileKeyColumns);
}

// The area under the header and its gap, less the window's gap at the bottom: the frames, the divider and
// the library.
Rect bodyOf(Rect page, int line, int gap)
{
    return page.withTrimmedTop(gap + linesOf(line, headerLines) + gap).reduced(gap, 0).withTrimmedBottom(gap);
}

// A frame's middle: its share of what the frame holds inside its border and gap.
int middleWidth(int framesWidth, int gap, int border)
{
    const auto frame = (framesWidth - gap) / 2;
    return shareOf(frame - 2 * (border + gap), middleShare);
}

// The middle's least height: the polar viewer (as wide as the tile less its gaps) and the mixer's outer
// column at its least (the S|O switch, the filter).
int middleLeastHeight(int width, int line, int gap)
{
    const auto polar = std::max(0, width - 2 * gap) + 2 * gap;
    const auto mixer = linesOf(line, modeSwitchLines) + linesOf(line, minFilterLines) + 2 * gap;
    return polar + gap + mixer;
}

// The frames' height for a share, held where the lanes keep a line a stem, the middle its polar viewer and
// its mixer, and the library its rows.
int framesHeight(Rect body, int line, int gap, int border, float share)
{
    const auto free = body.getHeight() - gap;
    const auto column = fixedColumnHeight(line, gap) + linesOf(line, minLaneLines);
    const auto middle = middleLeastHeight(middleWidth(body.getWidth(), gap, border), line, gap);
    const auto lowest = std::max(column, middle) + 2 * (border + gap);
    const auto highest = free - linesOf(line, minLibraryLines);
    return juce::jlimit(std::min(lowest, highest), std::max(lowest, highest), shareOf(free, clampDeckShare(share)));
}

// Deck A's column, top to bottom: title, lanes (the stem controls at their inner side, the right), overview,
// the four tiles of keys (3D, HOTCUE, PITCH, PLAY, from the outside in).
void layColumn(Deck& d, int line, int gap, int keyWidth)
{
    auto column = d.column;
    d.title = column.removeFromTop(linesOf(line, titleLines));
    column.removeFromTop(gap);
    auto tiles = column.removeFromBottom(tileHeightOf(linesOf(line, keyLines), gap, tileRows));
    const auto tileWidth = tileKeyColumns * keyWidth + 3 * gap;
    juce::Rectangle<int>* const order[] = {&d.shotTile, &d.hotTile, &d.pitchTile, &d.playTile};
    for (auto* tile : order)
    {
        *tile = tiles.removeFromLeft(tileWidth);
        tiles.removeFromLeft(gap);
    }
    column.removeFromBottom(gap);
    d.overview = column.removeFromBottom(linesOf(line, overviewLines));
    column.removeFromBottom(gap);
    d.laneControls = column.removeFromRight(shareOf(d.column.getWidth(), laneControlsShare));
    d.strip = column;
}

// Deck A's half of the middle: the polar tile (the sphere alone) over the mixer's three tiles,
// from the inside (the right) outwards: volume, GAIN and EQ, then the S|O switch over the filter.
void layMiddle(Deck& d, int line, int gap)
{
    auto middle = d.middle;
    // The polar viewer is as wide as its tile less a gap each side (2026-12-09, "large polar"); the
    // mixer takes what is left under it.
    const auto side = std::max(0, std::min(middle.getWidth(), middle.getHeight()) - 2 * gap);
    d.polar = middle.removeFromTop(gap + side + gap);
    middle.removeFromTop(gap);
    d.sphere = d.polar.reduced(gap).withSizeKeepingCentre(side, side);

    const auto inner = std::max(0, middle.getWidth() - 2 * gap);
    const auto outerWidth = shareOf(inner, volumeTileShare);
    d.volume = middle.removeFromRight(outerWidth);
    middle.removeFromRight(gap);
    auto column = middle.removeFromLeft(outerWidth);
    middle.removeFromLeft(gap);
    d.eq = middle;
    const auto switchHeight = linesOf(line, modeSwitchLines);
    d.modes = column.removeFromTop(switchHeight);
    column.removeFromTop(gap);
    d.filter = column;
}

Rect mirror(Rect r, Rect page)
{
    return {page.getX() + page.getRight() - r.getRight(), r.getY(), r.getWidth(), r.getHeight()};
}

Deck mirror(const Deck& a, Rect page)
{
    Deck b;
    Rect Deck::*const parts[] = {&Deck::frame,     &Deck::column,       &Deck::middle,    &Deck::title,     &Deck::modes,
                                 &Deck::strip,     &Deck::laneControls, &Deck::overview,  &Deck::shotTile,
                                 &Deck::hotTile,   &Deck::pitchTile,    &Deck::playTile,  &Deck::polar,
                                 &Deck::sphere,    &Deck::volume,       &Deck::eq,        &Deck::filter};
    for (const auto part : parts)
        b.*part = mirror(a.*part, page);
    return b;
}
} // namespace

float clampDeckShare(float share)
{
    if (std::isnan(share))
        return defaultDeckShare;
    return juce::jlimit(0.0f, 1.0f, share);
}

Layout layoutFor(Rect page, int lineHeight, float deckShare)
{
    Layout l;
    const auto line = lineHeight;
    const auto gap = linesOf(line, gapLines);
    l.gap = gap;
    l.border = std::max(1, shareOf(gap, borderOfGap));
    l.header = {page.getX() + gap, page.getY() + gap, page.getWidth() - 2 * gap, linesOf(line, headerLines)};
    l.gear = l.header.withLeft(l.header.getRight() - l.header.getHeight());

    auto body = bodyOf(page, line, gap);
    const auto upper = framesHeight(body, line, gap, l.border, deckShare);
    auto frames = body.removeFromTop(upper);
    l.divider = body.removeFromTop(gap);
    l.library = body;

    auto& a = l.deck[0];
    a.frame = frames.withWidth((frames.getWidth() - gap) / 2);
    auto inner = a.frame.reduced(l.border + gap);
    a.middle = inner.removeFromRight(shareOf(inner.getWidth(), middleShare));
    inner.removeFromRight(gap);
    a.column = inner;
    l.keyHeight = linesOf(line, keyLines);
    l.keyWidth = keyWidthOf(a.column.getWidth(), gap);
    layColumn(a, line, gap, l.keyWidth);
    layMiddle(a, line, gap);
    l.deck[1] = mirror(a, page);
    return l;
}

int tileHeight(const Layout& l, int rows)
{
    return tileHeightOf(l.keyHeight, l.gap, rows);
}

float deckShareFor(Rect page, int lineHeight, int dividerY)
{
    const auto gap = linesOf(lineHeight, gapLines);
    const auto body = bodyOf(page, lineHeight, gap);
    const auto free = body.getHeight() - gap;
    if (free <= 0)
        return defaultDeckShare;
    return clampDeckShare((float)(dividerY - body.getY()) / (float)free);
}

int deckAt(const Layout& l, juce::Point<int> point)
{
    for (int d = 0; d < decks; ++d)
        if (l.deck[d].frame.contains(point))
            return d;
    return -1;
}

std::vector<StemDirection> directionsFor(const DeckInput& input)
{
    if (input.events == nullptr || input.stemCount <= 0)
        return {};
    if (!input.played.empty())
    {
        auto played = input.played;
        played.resize(std::min((size_t)input.stemCount, played.size()));
        return played;
    }
    const auto beat = input.beat.value_or(std::numeric_limits<double>::lowest());
    auto directions = directionsAt(*input.events, input.stemCount, beat);
    directions.resize(std::min((size_t)input.stemCount, directions.size()));
    // Where no width event holds, the lane's width (the engine's fallback) instead of the format's default.
    for (size_t stem = 0; stem < directions.size() && stem < input.laneWidths.size(); ++stem)
    {
        const a3t::StemPose lane{0.0, 0.0, input.laneWidths[stem]};
        directions[stem].width = (float)a3t::poseAt(*input.events, (int)stem, beat, lane).width;
    }
    return directions;
}

std::vector<Blob> blobsFor(const DeckInput& input, int deck)
{
    std::vector<Blob> blobs;
    const auto directions = directionsFor(input);
    for (size_t stem = 0; stem < directions.size(); ++stem)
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

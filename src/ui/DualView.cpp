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

int tileHeightOf(int keyHeight, int gap, int rows)
{
    return rows * keyHeight + (rows + 1) * gap;
}

int tileWidthOf(int keyWidth, int gap)
{
    return tileKeyColumns * keyWidth + (tileKeyColumns + 1) * gap;
}

// The area under the header and its gap, less the window's gap at the bottom: the frames, the divider and
// the library.
Rect bodyOf(Rect page, int line, int gap)
{
    return page.withTrimmedTop(gap + linesOf(line, headerLines) + gap).reduced(gap, 0).withTrimmedBottom(gap);
}

struct Columns
{
    int keyWidth = 0, column = 0, middle = 0;
};

// How a frame's inside is shared out across. The middle has its share, the column's four tiles hold whole keys: what
// their rounding leaves is the middle's, so the tiles end where the lanes and the overview over them do. The divider has
// no say in it: no key changes its width under the hand.
Columns columnsOf(int inside, int gap)
{
    const auto room = inside - gap - shareOf(inside, middleShare);
    const auto tile = (room - 3 * gap) / 4;
    Columns c;
    c.keyWidth = std::max(1, (tile - (tileKeyColumns + 1) * gap) / tileKeyColumns);
    c.column = 4 * tileWidthOf(c.keyWidth, gap) + 3 * gap;
    c.middle = std::max(0, inside - gap - c.column);
    return c;
}

int frameWidth(Rect body, int gap)
{
    return (body.getWidth() - gap) / 2;
}

// What a frame needs besides its lanes' tile: border and gap, title, overview, the tiles of keys, the gaps between.
int heightWithoutLanes(int line, int gap, int border)
{
    return 2 * (border + gap) + linesOf(line, titleLines) + linesOf(line, overviewLines)
           + tileHeightOf(linesOf(line, keyLines), gap, tileRows) + 3 * gap;
}

// The frames' height: as dragged, or while nobody has dragged the share or what a polar view as wide as the middle
// needs, whichever is more; held where the lanes keep a line a stem and the library its rows.
int framesHeight(Rect body, int line, int gap, int border, int middle, std::optional<float> share)
{
    const auto free = body.getHeight() - gap;
    const auto fixed = heightWithoutLanes(line, gap, border);
    const auto lowest = fixed + linesOf(line, minLaneLines) + 2 * gap;
    const auto highest = free - linesOf(line, minLibraryLines);
    const auto wanted = share ? shareOf(free, clampDeckShare(*share)) : std::max(shareOf(free, defaultDeckShare), fixed + middle);
    if (highest < lowest) // a window too low for both: each side gives half of what is missing
        return (lowest + highest) / 2;
    return juce::jlimit(lowest, highest, wanted);
}

// Deck A's title: the letter, the name and the tempo over the column, the time and S|O over the middle.
void layTitle(Deck& d, int gap)
{
    auto outer = d.title.withRight(d.column.getRight()), inner = d.title.withLeft(d.middle.getX());
    auto& t = d.titleParts;
    t.letter = outer.removeFromLeft(d.title.getHeight());
    outer.removeFromLeft(gap);
    outer.removeFromRight(gap);
    t.tempo = outer.removeFromRight(shareOf(d.column.getWidth(), titleTempoShare));
    outer.removeFromRight(gap);
    t.name = outer;
    t.modes = inner.removeFromRight(shareOf(d.title.getHeight(), modesWidthShare));
    inner.removeFromRight(gap);
    t.time = inner;
}

// The pads take their tile's four key rows, or leave BEAT JUMP a key and its gaps at the bottom. Returns a pad's height.
int layPadTile(Deck& d, int keyHeight, int gap, bool beatJump)
{
    if (!beatJump)
        return keyHeight;
    d.jumpTile = d.hotTile.removeFromBottom(tileHeightOf(keyHeight, gap, 1));
    d.hotTile.removeFromBottom(gap);
    return (d.hotTile.getHeight() - (padRows + 1) * gap) / padRows;
}

// Deck A's column, top to bottom: the lanes (the stem controls at their inner side, the right), which take what is left,
// the overview, the four tiles of keys (3D, HOTCUE, PITCH, PLAY, from the outside in).
void layColumn(Deck& d, int line, int gap, int keyWidth)
{
    auto column = d.column;
    auto tiles = column.removeFromBottom(tileHeightOf(linesOf(line, keyLines), gap, tileRows));
    for (auto* tile : {&d.shotTile, &d.hotTile, &d.pitchTile, &d.playTile})
    {
        *tile = tiles.removeFromLeft(tileWidthOf(keyWidth, gap));
        tiles.removeFromLeft(gap);
    }
    column.removeFromBottom(gap);
    d.overviewTile = column.removeFromBottom(linesOf(line, overviewLines));
    d.overview = d.overviewTile.reduced(gap);
    column.removeFromBottom(gap);
    d.lanes = column;
    d.strip = d.lanes.reduced(gap);
    d.laneControls = d.strip.removeFromRight(shareOf(d.strip.getWidth(), laneControlsShare));
}

// Deck A's half of the middle: the polar tile, a square no higher than the lanes beside it, and under it the mixer's
// three tiles from the inside (the right) outwards: volume, GAIN and EQ, FILTER with the headphone key at its bottom.
// Where the lanes are higher than the middle is wide, the rest of their height is the mixer's.
void layMiddle(Deck& d, int gap, int keyWidth, int keyHeight)
{
    auto middle = d.middle;
    const auto side = std::min(middle.getWidth(), d.lanes.getHeight());
    d.polar = middle.removeFromTop(side).withSizeKeepingCentre(side, side);
    d.sphere = d.polar.reduced(gap);
    middle.removeFromTop(gap);

    const auto tiles = std::max(0, middle.getWidth() - 2 * gap);
    d.volume = middle.removeFromRight(shareOf(tiles, volumeShare));
    middle.removeFromRight(gap);
    d.eq = middle.removeFromRight(shareOf(tiles, eqShare));
    middle.removeFromRight(gap);
    d.filter = middle;
    d.phonesKey = d.filter.withTrimmedBottom(gap).removeFromBottom(keyHeight);
    d.phonesKey = d.phonesKey.withSizeKeepingCentre(std::min(keyWidth, d.filter.getWidth()), keyHeight);
}

Rect mirror(Rect r, Rect page)
{
    return {page.getX() + page.getRight() - r.getRight(), r.getY(), r.getWidth(), r.getHeight()};
}

Deck mirror(const Deck& a, Rect page)
{
    Deck b;
    for (const auto part : {&Deck::frame, &Deck::column, &Deck::middle, &Deck::title, &Deck::lanes, &Deck::strip,
                            &Deck::laneControls, &Deck::overviewTile, &Deck::overview, &Deck::shotTile, &Deck::hotTile,
                            &Deck::pitchTile, &Deck::playTile, &Deck::polar, &Deck::sphere, &Deck::volume, &Deck::eq,
                            &Deck::filter, &Deck::phonesKey})
        b.*part = mirror(a.*part, page);
    if (!a.jumpTile.isEmpty())
        b.jumpTile = mirror(a.jumpTile, page);
    for (const auto part : {&TitleParts::letter, &TitleParts::name, &TitleParts::tempo, &TitleParts::time, &TitleParts::modes})
        b.titleParts.*part = mirror(a.titleParts.*part, page);
    return b;
}
} // namespace

float clampDeckShare(float share)
{
    if (std::isnan(share))
        return defaultDeckShare;
    return juce::jlimit(0.0f, 1.0f, share);
}

Layout layoutFor(Rect page, int lineHeight, std::optional<float> deckShare, bool beatJump)
{
    Layout l;
    const auto line = lineHeight;
    const auto gap = linesOf(line, gapLines);
    l.gap = gap;
    l.border = std::max(1, shareOf(gap, borderOfGap));
    l.header = {page.getX() + gap, page.getY() + gap, page.getWidth() - 2 * gap, linesOf(line, headerLines)};
    l.gear = l.header.withLeft(l.header.getRight() - l.header.getHeight());

    auto body = bodyOf(page, line, gap);
    const auto columns = columnsOf(frameWidth(body, gap) - 2 * (l.border + gap), gap);
    auto frames = body.removeFromTop(framesHeight(body, line, gap, l.border, columns.middle, deckShare));
    l.divider = body.removeFromTop(gap);
    l.library = body;
    l.keyHeight = linesOf(line, keyLines);
    l.keyWidth = columns.keyWidth;

    auto& a = l.deck[0];
    a.frame = frames.withWidth(frameWidth(frames, gap));
    auto inside = a.frame.reduced(l.border + gap);
    a.title = inside.removeFromTop(linesOf(line, titleLines));
    inside.removeFromTop(gap);
    a.column = inside.removeFromLeft(columns.column);
    a.middle = inside.removeFromRight(columns.middle);
    layTitle(a, gap);
    layColumn(a, line, gap, l.keyWidth);
    l.padHeight = layPadTile(a, l.keyHeight, gap, beatJump);
    layMiddle(a, gap, l.keyWidth, l.keyHeight);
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

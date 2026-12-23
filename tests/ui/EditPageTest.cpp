// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
// The EDIT page under the header (feedback 2026-12-18), top to bottom: the deck select bar; the stem lanes across the
// full width; the three viewers (TOP, SIDE, 3D) side by side with HOTCUES beside them; the workflow row, no move bar
// over it (1 EVENT, 2 START POSITION over 3 LENGTH, 4 AZIMUTH, 6 ELEVATION, 7 WIDTH, 8 NEXT). One style for all.
#include "ui/EditPage.h"

#include <gtest/gtest.h>

namespace
{
using Rect = juce::Rectangle<int>;
struct Size
{
    int width, height;
};
// What the window leaves the page under its header (less the status line) at the laptop's sizes.
const Size sizes[] = {{1366, 680}, {1440, 800}, {1920, 990}, {1920, 1004}, {1600, 824}, {1366, 692}, {1280, 644}};
constexpr int line = 26;
std::vector<Rect> parts(const editpage::Layout& l);
// The displays the page is laid out for (2026-12-18), large to small: what each window (1920x1080, 1600x900, 1366x768,
// 1280x720) leaves the page at a line of 26, less the header and the status line.
constexpr Size screens[] = {{1920, 1004}, {1600, 824}, {1366, 692}, {1280, 644}};
constexpr Size reference = screens[0], laptop = screens[2];
// A key's full height, the one the PLAY page has: what the tiles' keys are at the reference.
const int fullKey = juce::roundToInt((float)line * editpage::keyLines);

editpage::Layout layoutAt(Size size)
{
    return editpage::layoutFor(Rect(0, 0, size.width, size.height), line);
}

juce::String rectsOf(const editpage::Layout& l)
{
    juce::String out;
    for (const auto& r : parts(l))
        out << r.toString() << ";";
    out << l.hotcuePads.toString() << ";" << l.listen.toString() << ";";
    const auto& k = l.keys;
    out << k.width << " " << k.height << " " << k.gap << " " << k.padding << " " << k.caption << " " << k.head << " "
        << k.foot << " " << l.barHeight << " " << l.gap;
    return out;
}

std::vector<Rect> parts(const editpage::Layout& l)
{
    std::vector<Rect> out{l.deckBar[0], l.deckBar[1], l.laneControls, l.strip, l.hotcue};
    out.insert(out.end(), l.viewers.begin(), l.viewers.end());
    out.insert(out.end(), l.workflow.begin(), l.workflow.end());
    return out;
}

// The row's columns at 1920 (1 EVENT, 2 START over 3 LENGTH, 4 AZIMUTH, 6 ELEVATION, 7 WIDTH, 8 NEXT; feedback 2026-12-18):
// the mockup's widths, MOTION with the 150 of the SPEED tile it took in, EVENT as wide as START for its paired keys,
// WIDTH (one pot) as wide as NEXT. What each column's share is measured against.
constexpr std::array<double, 6> columnWidths{236, 236, 330 + 150, 330, 150, 150};
using editpage::Tile;
// One tile per column, left to right: START POSITION stands for its column (LENGTH sits under it).
constexpr std::array<Tile, 6> columnTiles{Tile::event, Tile::start, Tile::motion, Tile::height, Tile::width,
                                          Tile::next};
} // namespace

TEST(EditPage, EveryPartLiesInThePageAndNothingOverlaps)
{
    for (const auto size : sizes)
    {
        const Rect page(0, 0, size.width, size.height);
        const auto l = editpage::layoutFor(page, line);
        const auto rects = parts(l);
        for (size_t i = 0; i < rects.size(); ++i)
        {
            EXPECT_FALSE(rects[i].isEmpty()) << i << " at " << size.width;
            EXPECT_TRUE(page.contains(rects[i])) << i << " at " << size.width;
            for (size_t j = i + 1; j < rects.size(); ++j)
                EXPECT_FALSE(rects[i].intersects(rects[j])) << i << " and " << j << " at " << size.width;
        }
        EXPECT_TRUE(l.hotcue.contains(l.hotcuePads)) << size.width;
        EXPECT_TRUE(l.hotcue.contains(l.listen)) << size.width;
        EXPECT_LT(l.hotcuePads.getBottom(), l.listen.getY()) << "LISTEN EVENT under the pads";
    }
}

// The selector bar sits right under the header (2026-12-18): the page's first bar, A at the left, B at the right.
TEST(EditPage, TheDeckSelectBarComesFirst)
{
    for (const auto size : sizes)
    {
        const Rect page(0, 0, size.width, size.height);
        const auto l = editpage::layoutFor(page, line);
        EXPECT_EQ(l.deckBar[0].getY(), page.getY()) << size.width;
        EXPECT_EQ(l.deckBar[0].getY(), l.deckBar[1].getY());
        EXPECT_LT(l.deckBar[0].getRight(), l.deckBar[1].getX()) << "A at the left, B at the right";
        for (const auto& r : parts(l))
            if (r != l.deckBar[0] && r != l.deckBar[1])
                EXPECT_GE(r.getY(), l.deckBar[0].getBottom() + l.gap) << "everything under it, " << size.width;
    }
}

// Each deck's bar ends in two small keys, < and > (previous and next track): inside the bar, side by side, the
// previous one first, both as high as a key, the header's room left of them.
TEST(EditPage, EachDeckBarEndsInItsPreviousAndNextKeys)
{
    for (const auto size : sizes)
    {
        const auto l = editpage::layoutFor(Rect(0, 0, size.width, size.height), line);
        for (int d = 0; d < editpage::decks; ++d)
        {
            const auto prev = l.prevKey[d], next = l.nextKey[d];
            EXPECT_TRUE(l.deckBar[d].contains(prev)) << size.width;
            EXPECT_TRUE(l.deckBar[d].contains(next)) << size.width;
            EXPECT_LT(prev.getRight(), next.getX());
            EXPECT_EQ(prev.getHeight(), l.keys.height);
            EXPECT_EQ(next.getHeight(), l.keys.height);
            EXPECT_EQ(prev.getWidth(), next.getWidth());
            EXPECT_LT(prev.getWidth(), l.keys.width) << "small keys";
            EXPECT_GT(prev.getWidth(), 0);
            EXPECT_LT(next.getRight(), l.deckBar[d].getRight());
            EXPECT_GT(prev.getX(), l.deckBar[d].getX() + l.deckBar[d].getWidth() / 2) << "at the bar's end";
        }
    }
}

// The lanes run the full width under the deck bar; the three viewers sit side by side under them, as large as each
// other, with HOTCUES at their right; then the workflow row.
TEST(EditPage, TheLanesRunTheFullWidthOverTheViewersAndTheHotCues)
{
    for (const auto size : sizes)
    {
        const Rect page(0, 0, size.width, size.height);
        const auto l = editpage::layoutFor(page, line);
        EXPECT_EQ(l.laneControls.getX(), page.getX() + l.gap) << "from the left edge";
        EXPECT_EQ(l.laneControls.getRight(), l.strip.getX()) << "the stems' G W M S at the lanes' left";
        EXPECT_EQ(l.strip.getRight(), page.getRight() - l.gap) << "to the right edge";
        EXPECT_EQ(l.laneControls.getY(), l.strip.getY());
        EXPECT_EQ(l.laneControls.getHeight(), l.strip.getHeight());

        const auto& v = l.viewers;
        for (size_t i = 0; i < v.size(); ++i)
        {
            EXPECT_GE(v[i].getY(), l.strip.getBottom() + l.gap) << "under the lanes: " << i;
            EXPECT_EQ(v[i].getY(), v[0].getY()) << "one row";
            EXPECT_EQ(v[i].getWidth(), v[0].getWidth()) << "as large as each other";
            EXPECT_EQ(v[i].getHeight(), v[0].getHeight());
        }
        EXPECT_EQ(v[0].getX(), page.getX() + l.gap);
        for (size_t i = 1; i < v.size(); ++i)
            EXPECT_EQ(v[i].getX(), v[i - 1].getRight() + l.gap) << "left to right: TOP, SIDE, 3D";
        EXPECT_EQ(l.viewer(editpage::Viewer::top), v[0]);
        EXPECT_EQ(l.viewer(editpage::Viewer::tilt), v[2]);

        EXPECT_EQ(l.hotcue.getX(), v.back().getRight() + l.gap) << "HOTCUES beside the viewers";
        EXPECT_EQ(l.hotcue.getY(), v[0].getY());
        EXPECT_EQ(l.hotcue.getHeight(), v[0].getHeight());
        EXPECT_EQ(l.hotcue.getRight(), page.getRight() - l.gap);

        const auto row = l.tile(Tile::event);
        for (const auto t : columnTiles)
        {
            EXPECT_GE(l.tile(t).getY(), v[0].getBottom() + l.gap) << "the tile area under the viewers";
            EXPECT_EQ(l.tile(t).getY(), row.getY()) << "one row";
        }
        for (const auto t : {Tile::motion, Tile::height, Tile::width, Tile::next})
            EXPECT_EQ(l.tile(t).getHeight(), row.getHeight()) << "the full row's height";
        for (size_t i = 1; i < columnTiles.size(); ++i)
            EXPECT_EQ(l.tile(columnTiles[i]).getX(), l.tile(columnTiles[i - 1]).getRight() + l.gap) << "left to right: " << i;
        EXPECT_EQ(l.tile(Tile::event).getX(), l.gap);
        EXPECT_EQ(l.tile(Tile::next).getRight(), page.getRight() - l.gap) << "the row runs the full width";
        EXPECT_EQ(l.workflow[0].getBottom(), page.getBottom() - l.gap) << "the last row";
    }
}

TEST(EditPage, AllBarsShareOneStyle)
{
    for (const auto size : sizes)
    {
        const auto l = editpage::layoutFor(Rect(0, 0, size.width, size.height), line);
        EXPECT_EQ(l.deckBar[0].getHeight(), l.barHeight);
        EXPECT_EQ(l.barHeight, fullKey + 2 * l.keys.gap) << "a full key and a key gap above and below it, at every size";
        const auto& k = l.keys;
        EXPECT_EQ(l.workflow[0].getHeight(),
                  2 * k.padding + k.head + editpage::tileKeyRows * k.height + editpage::tileKeyRows * k.gap + k.foot)
            << "a head, five key rows and a foot line";
        EXPECT_GT(k.head, 0);
        EXPECT_GT(k.foot, 0);
        EXPECT_NEAR((double)l.keys.width / size.width, 70.0 / 1920.0, 0.002) << "a key: 70 wide at 1920";
        EXPECT_GT(l.keys.gap, 0);
        EXPECT_GT(l.keys.padding, l.keys.gap);
    }
}

TEST(EditPage, TheColumnsTakeTheMockupsSharesOfTheRow)
{
    const auto l = editpage::layoutFor(Rect(0, 0, 1920, 990), line);
    double mockupTotal = 0.0, total = 0.0;
    for (size_t i = 0; i < columnTiles.size(); ++i)
    {
        mockupTotal += columnWidths[i];
        total += l.tile(columnTiles[i]).getWidth();
    }
    for (size_t i = 0; i < columnTiles.size(); ++i)
        EXPECT_NEAR(l.tile(columnTiles[i]).getWidth() / total, columnWidths[i] / mockupTotal, 0.002) << i;
    EXPECT_EQ(editpage::tiles, 7) << "no 5 SPEED (its pot went into 4 AZIMUTH), 7 WIDTH between 6 and 8 (2026-12-18)";
    const auto pads = l.hotcuePads;
    EXPECT_GT(pads.getHeight(), editpage::hotcueRows * l.keys.gap) << "four rows of pads";
    EXPECT_EQ(l.listen.getHeight(), juce::roundToInt(editpage::listenKeys * (float)l.keys.height));
}

// 2 START POSITION and 3 LENGTH stand over each other in one column (feedback 2026-12-18), each half the row high:
// START at the row's top, LENGTH under it down to the row's bottom, a gap between.
TEST(EditPage, StartPositionStandsOverLengthEachHalfTheRow)
{
    for (const auto size : sizes)
    {
        const auto l = editpage::layoutFor(Rect(0, 0, size.width, size.height), line);
        const auto row = l.tile(Tile::event), start = l.tile(Tile::start), length = l.tile(Tile::length);
        EXPECT_EQ(start.getX(), length.getX()) << "one column, " << size.width;
        EXPECT_EQ(start.getWidth(), length.getWidth());
        EXPECT_EQ(start.getY(), row.getY()) << "START on top";
        EXPECT_EQ(length.getY(), start.getBottom() + l.gap) << "LENGTH under it";
        EXPECT_EQ(length.getBottom(), row.getBottom());
        EXPECT_NEAR(start.getHeight(), (row.getHeight() - l.gap) / 2.0, 1.0) << "half the row";
        EXPECT_NEAR(length.getHeight(), start.getHeight(), 1.0);
    }
}

// Between the deck bar and the workflow row, the lanes take their share of the height and the viewers the rest.
TEST(EditPage, TheLanesAndTheViewersShareTheHeight)
{
    for (const auto size : sizes)
    {
        const auto l = editpage::layoutFor(Rect(0, 0, size.width, size.height), line);
        const auto room = l.viewers[0].getBottom() - l.strip.getY() - l.gap;
        EXPECT_NEAR((double)l.strip.getHeight() / room, editpage::lanesShare, 0.01) << size.width;
        EXPECT_GT(l.viewers[0].getHeight(), l.strip.getHeight()) << "the viewers the larger part";
    }
}

// The move bar is dissolved into tile 1 (2026-12-18): no bar between the viewers and the workflow row, the lanes and the
// viewers take its height.
TEST(EditPage, NoMoveBarTheViewersTakeItsHeight)
{
    for (const auto size : sizes)
    {
        const auto l = editpage::layoutFor(Rect(0, 0, size.width, size.height), line);
        EXPECT_EQ(l.workflow[0].getY(), l.viewers[0].getBottom() + l.gap) << "the row right under the viewers, " << size.width;
        EXPECT_EQ(l.hotcue.getBottom(), l.viewers[0].getBottom());
        EXPECT_EQ(l.strip.getY(), l.deckBar[0].getBottom() + l.gap) << "the lanes right under the deck bar";
    }
}

// At 1920x1080 the page is as it was before small displays (2026-12-18): every rect and every key size pinned.
TEST(EditPage, TheReferencePageKeepsItsLayout)
{
    EXPECT_EQ(rectsOf(layoutAt(reference)),
              "8 0 948 50;964 0 948 50;8 58 114 255;122 58 1790 255;1661 321 251 383;8 321 543 383;559 321 543 383;"
              "1110 321 543 383;8 712 278 284;294 712 278 138;294 858 278 138;580 712 566 284;1154 712 389 284;"
              "1551 712 177 284;1736 712 176 284;1671 363 231 268;1671 637 231 57;70 38 6 10 16 26 18 50 8");
}

// Down to the reference's height in font lines the tiles' keys keep their full height; under it they give back
// height as the page loses it, a key at a time, never a jump, down to a floor.
TEST(EditPage, TheTilesKeysShrinkSmoothlyUnderTheReference)
{
    for (int h = reference.height + 100; h >= reference.height - 10; --h)
        EXPECT_EQ(layoutAt({reference.width, h}).keys.height, fullKey) << h;
    int previous = fullKey;
    for (int h = reference.height; h >= 500; --h)
    {
        const auto key = layoutAt({1366, h}).keys.height;
        EXPECT_LE(key, previous) << "never taller on a lower page: " << h;
        EXPECT_GE(key, previous - 1) << "no jump: " << h;
        EXPECT_GE(key, juce::roundToInt(0.4f * (float)fullKey)) << "a floor: " << h;
        previous = key;
    }
    EXPECT_LE(layoutAt(laptop).keys.height, juce::roundToInt(0.6f * (float)fullKey)) << "1366x768 gives back";
}

// The workflow row's share of the page falls under the reference's: it is the row that gives the height back.
TEST(EditPage, TheTileRowGivesItsHeightBackOnSmallDisplays)
{
    const auto share = [](Size size) { return (double)layoutAt(size).workflow[0].getHeight() / size.height; };
    const auto atReference = share(reference);
    for (const auto size : screens)
        EXPECT_LE(share(size), atReference + 1e-9) << size.width << "x" << size.height;
    EXPECT_LE(layoutAt(laptop).workflow[0].getHeight(), 0.7 * layoutAt(reference).workflow[0].getHeight())
        << "1366x768: the row a good part lower";
}

// At 1366x768 the lanes and the HOTCUES pads take what the row gave back (2026-12-18: the lanes were 33 px a stem, the
// pads 22 high): four stems at least a full key high each, a pad row close to a full key.
TEST(EditPage, OnTheLaptopTheLanesAndPadsComeCloseToAKey)
{
    const auto l = layoutAt(laptop);
    EXPECT_GE(l.strip.getHeight(), 4 * fullKey) << "four lanes";
    const auto padRow = (l.hotcuePads.getHeight() - (editpage::hotcueRows - 1) * l.keys.gap) / editpage::hotcueRows;
    EXPECT_GE(padRow, juce::roundToInt(0.9f * (float)fullKey)) << "a pad row";
    for (const auto size : screens)
    {
        const auto at = layoutAt(size);
        EXPECT_GE(at.strip.getHeight(), 3 * fullKey) << size.width;
        EXPECT_GE(at.hotcuePads.getHeight(), editpage::hotcueRows * at.keys.height) << size.width;
    }
}

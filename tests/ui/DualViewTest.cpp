// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "ui/DualView.h"

#include <gtest/gtest.h>

#include <cmath>

// The PLAY page, mirrored decks (mockup play-mirrored, approved 2026-12-09): the key row across the top, two
// framed decks under it (A at the left, B its mirror image at the right; each frame holds its deck's column and
// its half of the middle), a divider, and the library across the bottom. One gap everywhere.
namespace
{
using Rect = juce::Rectangle<int>;

// The content the window gives the page (the whole window less the status line) at the laptop's sizes, and
// one font line (the window's: the default font's height times 1.7).
struct Size
{
    int width, height;
};
const Size sizes[] = {{1366, 742}, {1440, 874}, {1920, 1054}};
constexpr int line = 26;

std::vector<Rect> deckParts(const dualview::Deck& d)
{
    return {d.title, d.modes, d.laneControls, d.strip, d.overview, d.shotTile, d.hotTile, d.pitchTile, d.playTile, d.sphere,
            d.volume, d.eq, d.filter};
}

// Every tile of the page that holds something: the header's, the decks' and the library's.
std::vector<Rect> tiles(const dualview::Layout& l)
{
    std::vector<Rect> out{l.header, l.divider, l.library};
    for (const auto& d : l.deck)
    {
        const auto parts = deckParts(d);
        out.insert(out.end(), parts.begin(), parts.end());
    }
    return out;
}

// Deck B's rect where deck A's lies, mirrored about the page's vertical centre line.
Rect mirrored(Rect a, Rect page)
{
    return {page.getX() + page.getRight() - a.getRight(), a.getY(), a.getWidth(), a.getHeight()};
}
} // namespace

TEST(DualView, EveryTileLiesInThePageAndNothingOverlaps)
{
    for (const auto size : sizes)
    {
        const Rect page(0, 0, size.width, size.height);
        const auto l = dualview::layoutFor(page, line);
        auto rects = tiles(l);
        rects.erase(rects.begin()); // the header holds the tab keys, the pots and the gear key: below
        for (size_t i = 0; i < rects.size(); ++i)
        {
            EXPECT_FALSE(rects[i].isEmpty()) << i << " at " << size.width;
            EXPECT_TRUE(page.contains(rects[i])) << i << " at " << size.width;
            for (size_t j = i + 1; j < rects.size(); ++j)
                EXPECT_FALSE(rects[i].intersects(rects[j])) << i << "/" << j << " at " << size.width;
        }
        EXPECT_TRUE(l.header.contains(l.gear));
        EXPECT_FALSE(l.header.intersects(l.deck[0].frame) || l.header.intersects(l.deck[1].frame));
    }
}

// The decks are mirror images: every one of B's rects is A's, mirrored about the page's centre line.
TEST(DualView, DeckBIsDeckAMirrored)
{
    for (const auto size : sizes)
    {
        const Rect page(0, 0, size.width, size.height);
        const auto l = dualview::layoutFor(page, line);
        const auto& a = l.deck[0];
        const auto& b = l.deck[1];
        EXPECT_EQ(b.frame, mirrored(a.frame, page)) << size.width;
        const auto partsA = deckParts(a), partsB = deckParts(b);
        for (size_t i = 0; i < partsA.size(); ++i)
            EXPECT_EQ(partsB[i], mirrored(partsA[i], page)) << i << " at " << size.width;
        EXPECT_LT(a.frame.getRight(), b.frame.getX());
    }
}

// From the middle outwards: deck A's middle at its right (beside B), its column at its left; the stem
// controls on the inner side of the lanes, the waveforms outside; the mixer tiles from the inside: volume,
// GAIN and EQ, WIDTH over the filter.
TEST(DualView, TheInnerSideFacesTheOtherDeck)
{
    const auto l = dualview::layoutFor({0, 0, 1920, 1054}, line);
    const auto& a = l.deck[0];
    EXPECT_LT(a.column.getRight(), a.middle.getX());
    EXPECT_LE(a.strip.getRight(), a.laneControls.getX());
    EXPECT_EQ(a.strip.getY(), a.laneControls.getY());
    EXPECT_EQ(a.strip.getHeight(), a.laneControls.getHeight());
    EXPECT_LT(a.eq.getRight(), a.volume.getX());
    EXPECT_LT(a.modes.getRight(), a.eq.getX());
    EXPECT_EQ(a.modes.getX(), a.filter.getX());
    EXPECT_EQ(a.modes.getWidth(), a.filter.getWidth());
    EXPECT_LT(a.modes.getBottom(), a.filter.getY());
    EXPECT_EQ(a.filter.getBottom(), a.volume.getBottom()) << "no SHIFT tile under the filter: SHIFT is the header's";
    EXPECT_EQ(a.eq.getBottom(), a.volume.getBottom());
    EXPECT_EQ(a.eq.getY(), a.volume.getY());
    EXPECT_EQ(a.modes.getY(), a.volume.getY()) << "the outer column starts at the mixer's top: no WIDTH tile";
}

// One gap everywhere: window and header, header and frame, frame and frame, frame and divider and library,
// frame and its tiles (inside its border), tile and tile; the window's edges too.
TEST(DualView, OneGapEverywhere)
{
    for (const auto size : sizes)
    {
        const Rect page(0, 0, size.width, size.height);
        const auto l = dualview::layoutFor(page, line);
        const auto g = l.gap;
        ASSERT_GT(g, 0);
        EXPECT_EQ(g, juce::roundToInt((float)line * dualview::gapLines));
        const auto& a = l.deck[0];
        const auto inset = l.border + g; // a frame's border, then the gap
        EXPECT_EQ(l.header.getY() - page.getY(), g);
        EXPECT_EQ(l.header.getX() - page.getX(), g);
        EXPECT_EQ(page.getRight() - l.header.getRight(), g);
        EXPECT_EQ(a.frame.getY() - l.header.getBottom(), g);
        EXPECT_EQ(a.frame.getX() - page.getX(), g);
        EXPECT_EQ(l.deck[1].frame.getX() - a.frame.getRight(), g) << size.width;
        EXPECT_EQ(l.divider.getY(), a.frame.getBottom());
        EXPECT_EQ(l.divider.getHeight(), g);
        EXPECT_EQ(l.library.getY(), l.divider.getBottom());
        EXPECT_EQ(page.getBottom() - l.library.getBottom(), g);
        EXPECT_EQ(l.library.getX(), a.frame.getX());
        EXPECT_EQ(l.library.getRight(), l.deck[1].frame.getRight());

        EXPECT_EQ(a.title.getY() - a.frame.getY(), inset);
        EXPECT_EQ(a.title.getX() - a.frame.getX(), inset);
        EXPECT_EQ(a.frame.getRight() - a.volume.getRight(), inset);
        EXPECT_EQ(a.frame.getBottom() - a.shotTile.getBottom(), inset);
        EXPECT_EQ(a.frame.getBottom() - a.volume.getBottom(), inset);
        EXPECT_EQ(a.middle.getY() - a.frame.getY(), inset);

        // The column, top to bottom.
        EXPECT_EQ(a.strip.getY() - a.title.getBottom(), g) << "no mode bar between them";
        EXPECT_EQ(a.overview.getY() - a.strip.getBottom(), g);
        EXPECT_GE(a.shotTile.getY() - a.overview.getBottom(), g) << "the tiles under the overview";
        // Four tiles side by side, outer to inner: 3D, HOTCUE, PITCH, PLAY; one gap between them.
        EXPECT_EQ(a.shotTile.getX(), a.column.getX());
        EXPECT_EQ(a.hotTile.getX() - a.shotTile.getRight(), g);
        EXPECT_EQ(a.pitchTile.getX() - a.hotTile.getRight(), g);
        EXPECT_EQ(a.playTile.getX() - a.pitchTile.getRight(), g);
        EXPECT_LE(a.playTile.getRight(), a.column.getRight());
        EXPECT_GE(a.playTile.getRight(), a.column.getRight() - 2 * g) << "the tiles fill the column";
        for (const auto* tile : {&a.shotTile, &a.hotTile, &a.pitchTile, &a.playTile})
        {
            EXPECT_EQ(tile->getBottom(), a.shotTile.getBottom()) << "bottom aligned";
            EXPECT_EQ(tile->getHeight(), a.shotTile.getHeight()) << "all four rows high";
            EXPECT_EQ(tile->getWidth(), a.shotTile.getWidth()) << "alike";
        }
        // The column beside the middle; the polar tile over the mixer's; the mixer's three side by side.
        EXPECT_EQ(a.middle.getX() - a.column.getRight(), g);
        EXPECT_EQ(a.eq.getY() - a.polar.getBottom(), g);
        EXPECT_EQ(a.eq.getX() - a.modes.getRight(), g);
        EXPECT_EQ(a.volume.getX() - a.eq.getRight(), g);
        // The outer column: the S|O switch, the filter (the width is a pot per stem now).
        EXPECT_EQ(a.filter.getY() - a.modes.getBottom(), g);
        // The polar tile: the sphere alone, the tile's width less a gap each side, a gap above and below.
        EXPECT_EQ(a.sphere.getWidth(), a.middle.getWidth() - 2 * g);
        EXPECT_EQ(a.sphere.getX() - a.middle.getX(), g);
        EXPECT_EQ(a.sphere.getY() - a.polar.getY(), g);
        EXPECT_EQ(a.polar.getBottom() - a.sphere.getBottom(), g);
    }
}

// The rows that hold text are font lines tall; the rest are shares, so the lanes take what is left.
TEST(DualView, TextRowsAreLinesTallAndTheLanesTakeTheRest)
{
    const auto l = dualview::layoutFor({0, 0, 1920, 1054}, line);
    const auto& a = l.deck[0];
    EXPECT_EQ(l.header.getHeight(), juce::roundToInt(dualview::headerLines * line));
    EXPECT_EQ(l.header.getHeight(), l.keyHeight) << "the header's keys (PLAY, EDIT, ...) are of the one key size";
    EXPECT_EQ(l.gear.getWidth(), l.gear.getHeight()) << "a square key, the header's height";
    EXPECT_EQ(l.gear.getRight(), l.header.getRight());
    EXPECT_EQ(a.title.getHeight(), juce::roundToInt(dualview::titleLines * line));
    EXPECT_EQ(a.modes.getHeight(), juce::roundToInt(dualview::modeSwitchLines * line));
    EXPECT_EQ(a.overview.getHeight(), juce::roundToInt(dualview::overviewLines * line));
    EXPECT_EQ(a.shotTile.getHeight(), dualview::tileHeight(l, 4)) << "four key rows";
    EXPECT_GT(a.strip.getHeight(), 4 * a.overview.getHeight()) << "four lanes, each taller than the overview";
    EXPECT_EQ(a.sphere.getWidth(), a.sphere.getHeight());
    EXPECT_EQ(a.sphere.getCentreX(), a.polar.getCentreX());
}

// The mockup at 1080p: the frames about 0.6 of the window's height, the middle about 0.29 of a frame, the
// stem controls 0.1 of the column, the volume tile and the outer column alike and wider than the EQ's.
TEST(DualView, ProportionsFollowTheMockup)
{
    const Rect page(0, 0, 1920, 1054);
    const auto l = dualview::layoutFor(page, line);
    const auto& a = l.deck[0];
    EXPECT_NEAR((double)a.frame.getHeight() / page.getHeight(), 0.6, 0.03);
    EXPECT_NEAR((double)a.middle.getWidth() / (a.column.getWidth() + l.gap + a.middle.getWidth()),
                dualview::middleShare, 0.01);
    EXPECT_NEAR((double)a.laneControls.getWidth() / a.column.getWidth(), dualview::laneControlsShare, 0.01);
    EXPECT_EQ(a.volume.getWidth(), a.modes.getWidth());
    EXPECT_GT(a.volume.getWidth(), a.eq.getWidth());
    EXPECT_GE(a.sphere.getWidth(), a.middle.getWidth() * 6 / 10) << "the polar viewer fills its tile";
}

// At the smallest laptop size every tile keeps room for what it holds.
TEST(DualView, EveryTileKeepsItsRoomAt1366x768)
{
    const auto l = dualview::layoutFor({0, 0, 1366, 742}, line);
    const auto& a = l.deck[0];
    EXPECT_GE(a.strip.getHeight(), 4 * line) << "four lanes of a line (the divider gives them more)";
    EXPECT_GE(a.sphere.getWidth(), 4 * line) << "big enough for four blobs";
    EXPECT_GE(a.eq.getHeight(), 4 * line) << "four pots and their captions";
    EXPECT_GE(a.modes.getHeight(), line) << "the S|O switch and its letters";
    EXPECT_GE(a.filter.getHeight(), juce::roundToInt(dualview::minFilterLines * line)) << "the FILTER pot and its caption";
    EXPECT_GE(a.laneControls.getWidth(), line * 3 / 2) << "a pot, M and S";
    EXPECT_GE(l.library.getHeight(), 5 * line) << "its strip and a few rows";
}

TEST(DualView, EveryRectIsAShareOfWhatItHangsOn)
{
    // The same page at twice the size, a line twice as tall: every rect doubles (to a few pixels).
    const auto small = dualview::layoutFor({0, 0, 1000, 600}, 20);
    const auto big = dualview::layoutFor({0, 0, 2000, 1200}, 40);
    const auto a = tiles(small), b = tiles(big);
    ASSERT_EQ(a.size(), b.size());
    for (const auto& r : a)
        ASSERT_FALSE(r.isEmpty()) << "a layout of nothing scales trivially";
    for (size_t i = 0; i < a.size(); ++i)
    {
        EXPECT_NEAR(a[i].getX() * 2, b[i].getX(), 4) << i;
        EXPECT_NEAR(a[i].getY() * 2, b[i].getY(), 4) << i;
        EXPECT_NEAR(a[i].getWidth() * 2, b[i].getWidth(), 4) << i;
        EXPECT_NEAR(a[i].getHeight() * 2, b[i].getHeight(), 4) << i;
    }
}

TEST(DualView, AnOffsetPageMovesEverythingWithIt)
{
    const auto at0 = dualview::layoutFor({0, 0, 1366, 742}, line);
    const auto moved = dualview::layoutFor({10, 200, 1366, 742}, line);
    const auto a = tiles(at0), b = tiles(moved);
    for (size_t i = 0; i < a.size(); ++i)
        EXPECT_EQ(b[i], a[i].translated(10, 200)) << i;
}

// ---- the divider: the library's height, set with the mouse -------------------------------------------

// A larger share gives the decks more of the page and the library less; the tiles of a frame move with it.
TEST(DualView, TheDeckShareSetsWhereTheDividerSits)
{
    const Rect page(0, 0, 1920, 1054);
    const auto less = dualview::layoutFor(page, line, 0.55f);
    const auto more = dualview::layoutFor(page, line, 0.75f);
    EXPECT_LT(less.divider.getY(), more.divider.getY());
    EXPECT_GT(less.library.getHeight(), more.library.getHeight());
    EXPECT_LT(less.deck[0].strip.getHeight(), more.deck[0].strip.getHeight()) << "the lanes take the change";
    EXPECT_EQ(less.deck[0].title.getHeight(), more.deck[0].title.getHeight());
    EXPECT_EQ(dualview::layoutFor(page, line).divider,
              dualview::layoutFor(page, line, dualview::defaultDeckShare).divider);
}

// The divider stops where either side would lose its room (decided 2026-12-09: no collapse to one pane): the
// decks keep a line a lane, the library its strip and a few rows. The share is kept between 0 and 1.
TEST(DualView, TheDividerStopsAtItsLimits)
{
    EXPECT_FLOAT_EQ(dualview::clampDeckShare(-1.0f), 0.0f);
    EXPECT_FLOAT_EQ(dualview::clampDeckShare(2.0f), 1.0f);
    EXPECT_FLOAT_EQ(dualview::clampDeckShare(0.6f), 0.6f);
    EXPECT_FLOAT_EQ(dualview::clampDeckShare(std::nanf("")), dualview::defaultDeckShare) << "a hand-edited NaN";
    for (const auto size : sizes)
    {
        const Rect page(0, 0, size.width, size.height);
        const auto top = dualview::layoutFor(page, line, 0.0f);
        const auto bottom = dualview::layoutFor(page, line, 1.0f);
        // At the top the frames are as low as their lanes or their middle allow, whichever needs more.
        const auto& t = top.deck[0];
        EXPECT_GE(t.strip.getHeight(), juce::roundToInt(dualview::minLaneLines * line) - 1) << size.width;
        EXPECT_GE(t.filter.getHeight(), juce::roundToInt(dualview::minFilterLines * line) - 1) << size.width;
        const auto laneBound = std::abs(t.strip.getHeight() - dualview::minLaneLines * line) <= 1;
        const auto leastMixer = juce::roundToInt(dualview::modeSwitchLines * line)
                                + juce::roundToInt(dualview::minFilterLines * line) + top.keyHeight + 2 * top.gap
                                + 2 * top.gap;
        const auto middleBound = std::abs(t.volume.getHeight() - leastMixer) <= 1;
        EXPECT_TRUE(laneBound || middleBound) << "no lower than either allows, " << size.width;
        EXPECT_NEAR(bottom.library.getHeight(), dualview::minLibraryLines * line, 1) << size.width;
        EXPECT_EQ(dualview::layoutFor(page, line, -3.0f).divider, top.divider);
        EXPECT_EQ(dualview::layoutFor(page, line, 7.0f).divider, bottom.divider);
        for (const auto* l : {&top, &bottom})
            for (const auto& r : tiles(*l))
            {
                EXPECT_FALSE(r.isEmpty()) << size.width;
                EXPECT_TRUE(page.contains(r)) << size.width;
            }
    }
}

// Dragged: the share whose divider sits where the mouse put it, and back (to a pixel).
TEST(DualView, ADraggedDividerGivesItsShare)
{
    for (const auto size : sizes)
    {
        const Rect page(0, 0, size.width, size.height);
        for (const auto share : {0.5f, 0.64f, 0.8f})
        {
            const auto l = dualview::layoutFor(page, line, share);
            const auto back = dualview::deckShareFor(page, line, l.divider.getY());
            EXPECT_NEAR(dualview::layoutFor(page, line, back).divider.getY(), l.divider.getY(), 1) << share;
        }
        EXPECT_FLOAT_EQ(dualview::deckShareFor(page, line, page.getY()), 0.0f);
        EXPECT_FLOAT_EQ(dualview::deckShareFor(page, line, page.getBottom()), 1.0f);
    }
}

// A track dropped on a deck: anywhere in its frame. The library and the header are no deck.
TEST(DualView, ThePointsOfADecksFrameBelongToThatDeck)
{
    const auto l = dualview::layoutFor({0, 0, 1440, 874}, line);
    EXPECT_EQ(dualview::deckAt(l, l.deck[0].title.getCentre()), 0);
    EXPECT_EQ(dualview::deckAt(l, l.deck[1].strip.getCentre()), 1);
    EXPECT_EQ(dualview::deckAt(l, l.deck[0].sphere.getCentre()), 0);
    EXPECT_EQ(dualview::deckAt(l, l.deck[1].volume.getCentre()), 1);
    EXPECT_EQ(dualview::deckAt(l, l.library.getCentre()), -1);
    EXPECT_EQ(dualview::deckAt(l, l.header.getCentre()), -1);
}

namespace
{
a3t::Event setpos(int stem, double beat, double azimuth, double elevation)
{
    a3t::Event e;
    e.type = a3t::EventType::setpos;
    e.stem = stem;
    e.beat = beat;
    e.azimuth = azimuth;
    e.elevation = elevation;
    return e;
}
} // namespace

TEST(DualView, BlobsComeFromBothDecksEventsAtTheirOwnPlayheads)
{
    // Deck A: four stems, stem 1 moves from the front to 90 degrees at beat 4 and stays.
    const std::vector<a3t::Event> eventsA{setpos(1, 4.0, 90.0, 10.0)};
    // Deck B: two stems, stem 0 sits at -45 from its beat 0.
    const std::vector<a3t::Event> eventsB{setpos(0, 0.0, -45.0, 0.0)};
    dualview::DeckInput a{&eventsA, 4, 8.0}, b{&eventsB, 2, 8.0};
    const auto blobs = dualview::blobsFor({a, b});
    ASSERT_EQ(blobs.size(), 6u) << "4 stems of A, 2 of B";
    EXPECT_EQ(blobs[0].deck, 0);
    EXPECT_EQ(blobs[3].stem, 3);
    EXPECT_EQ(blobs[4].deck, 1);
    EXPECT_EQ(blobs[4].stem, 0);
    EXPECT_FLOAT_EQ(blobs[1].direction.azimuth, 90.0f);
    EXPECT_FLOAT_EQ(blobs[1].direction.elevation, 10.0f);
    EXPECT_FLOAT_EQ(blobs[0].direction.azimuth, 0.0f) << "A's stem 0 has no event: its default";
    EXPECT_FLOAT_EQ(blobs[4].direction.azimuth, -45.0f);

    // Each deck at its own beat: A's event is not yet in force at beat 2, B's is.
    dualview::DeckInput early{&eventsA, 4, 2.0};
    const auto mixed = dualview::blobsFor({early, b});
    EXPECT_FLOAT_EQ(mixed[1].direction.azimuth, 0.0f);
    EXPECT_FLOAT_EQ(mixed[4].direction.azimuth, -45.0f);
}

TEST(DualView, ADeckWithoutATrackHasNoBlobsAndWithoutAGridStaysAtItsHomes)
{
    const std::vector<a3t::Event> events{setpos(0, 4.0, 90.0, 0.0)};
    dualview::DeckInput empty{nullptr, 0, std::nullopt};
    dualview::DeckInput gridless{&events, 4, std::nullopt};
    const auto blobs = dualview::blobsFor({empty, gridless});
    ASSERT_EQ(blobs.size(), 4u);
    EXPECT_EQ(blobs[0].deck, 1);
    EXPECT_FLOAT_EQ(blobs[0].direction.azimuth, 0.0f);
}

// A deck that plays hands in the poses its spatial engine plays: those are the blobs, not the events'
// homes (a shot moves a stem without any setpos), so the picture is where the sound is.
TEST(DualView, APlayedPoseWinsOverTheEvents)
{
    const std::vector<a3t::Event> events{setpos(1, 0.0, 90.0, 10.0)};
    dualview::DeckInput a{&events, 2, 8.0};
    a.played = std::vector<StemDirection>{{-30.0f, 5.0f, 80.0f}, {120.0f, 40.0f, 20.0f}, {1.0f, 1.0f, 1.0f}};
    dualview::DeckInput b{&events, 2, 8.0};
    const auto blobs = dualview::blobsFor({a, b});
    ASSERT_EQ(blobs.size(), 4u) << "the stem count still decides";
    EXPECT_FLOAT_EQ(blobs[0].direction.azimuth, -30.0f);
    EXPECT_FLOAT_EQ(blobs[0].direction.width, 80.0f);
    EXPECT_FLOAT_EQ(blobs[1].direction.azimuth, 120.0f) << "the played pose, not the setpos at 90";
    EXPECT_FLOAT_EQ(blobs[1].direction.elevation, 40.0f);
    EXPECT_FLOAT_EQ(blobs[3].direction.azimuth, 90.0f) << "a deck without played poses: its events";
}

// The 3D editor's polar view takes the same directions while its deck plays (2026-12-12): the panning shows.
TEST(DualView, TheDirectionsAreThePlayedPosesWhileThereAreAndTheEventsOtherwise)
{
    const std::vector<a3t::Event> events{setpos(1, 0.0, 90.0, 10.0)};
    dualview::DeckInput input{&events, 2, 8.0};
    auto directions = dualview::directionsFor(input);
    ASSERT_EQ(directions.size(), 2u);
    EXPECT_FLOAT_EQ(directions[1].azimuth, 90.0f) << "no played pose: the events'";
    input.played = std::vector<StemDirection>{{-30.0f, 5.0f, 80.0f}, {120.0f, 40.0f, 20.0f}, {1.0f, 1.0f, 1.0f}};
    directions = dualview::directionsFor(input);
    ASSERT_EQ(directions.size(), 2u) << "the stem count decides";
    EXPECT_FLOAT_EQ(directions[1].azimuth, 120.0f);
    EXPECT_FLOAT_EQ(directions[0].width, 80.0f);
    EXPECT_TRUE(dualview::directionsFor({nullptr, 2, 8.0}).empty()) << "without events: none";
}

// Without a width event in force a stem stands at its lane's live width (the W pot, 2026-12-18), not at 60; a setwidth
// in force wins, a resetwidth falls back to the lane's again. The engine's played poses carry it themselves.
TEST(DualView, WithoutAWidthEventAStemHasItsLanesWidth)
{
    a3t::Event wide, back;
    wide.type = a3t::EventType::setwidth;
    wide.stem = 1;
    wide.beat = 2.0;
    wide.width = 200.0;
    back = wide;
    back.type = a3t::EventType::resetwidth;
    back.beat = 6.0;
    const std::vector<a3t::Event> events{wide, back};
    dualview::DeckInput input{&events, 2, 4.0};
    input.laneWidths = {100.0, 30.0};
    auto directions = dualview::directionsFor(input);
    ASSERT_EQ(directions.size(), 2u);
    EXPECT_FLOAT_EQ(directions[0].width, 100.0f) << "no width event: the lane's";
    EXPECT_FLOAT_EQ(directions[1].width, 200.0f) << "the setwidth in force";
    input.beat = 8.0;
    directions = dualview::directionsFor(input);
    EXPECT_FLOAT_EQ(directions[1].width, 30.0f) << "after the reset: the lane's again";
    input.laneWidths.clear();
    directions = dualview::directionsFor(input);
    EXPECT_FLOAT_EQ(directions[1].width, (float)a3t::defaultWidthDegrees) << "no lanes given: the format's default";
}

TEST(DualView, ThePairSitsAHalfWidthEitherSideOfTheCentre)
{
    const auto front = dualview::pairEnds({0.0f, 0.0f, 60.0f});
    EXPECT_NEAR(front.left.azimuth, 30.0, 1e-3);
    EXPECT_NEAR(front.right.azimuth, -30.0, 1e-3);
    EXPECT_NEAR(front.left.elevation, 0.0, 1e-3);
    const auto turned = dualview::pairEnds({90.0f, 0.0f, 40.0f});
    EXPECT_NEAR(turned.left.azimuth, 110.0, 1e-3);
    EXPECT_NEAR(turned.right.azimuth, 70.0, 1e-3);
    const auto narrow = dualview::pairEnds({20.0f, 30.0f, 0.0f});
    EXPECT_NEAR(narrow.left.azimuth, 20.0, 1e-3) << "width 0: both on the centre";
    EXPECT_NEAR(narrow.right.elevation, 30.0, 1e-3);
}

// ---- the deck columns (mockup play-deck-columns, 2026-12-08) ----------------------------------------

// DECKS: per deck the stems' controls at the left of its lanes, as tall as the lanes, a share of the
// column wide; under its overview the deck's four tiles of keys.

TEST(DualView, EachDecksBlobsAreItsOwn)
{
    const std::vector<a3t::Event> a{setpos(0, 0.0, 90.0, 0.0)}, b{setpos(1, 0.0, -45.0, 20.0)};
    std::array<dualview::DeckInput, dualview::decks> inputs;
    inputs[0] = {&a, 4, 1.0, {}};
    inputs[1] = {&b, 2, 1.0, {}};
    const auto both = dualview::blobsFor(inputs);
    for (int d = 0; d < dualview::decks; ++d)
    {
        const auto own = dualview::blobsFor(inputs[(size_t)d], d);
        std::vector<dualview::Blob> expected;
        for (const auto& blob : both)
            if (blob.deck == d)
                expected.push_back(blob);
        ASSERT_EQ(own.size(), expected.size()) << d;
        ASSERT_EQ(own.size(), d == 0 ? 4u : 2u);
        for (size_t i = 0; i < own.size(); ++i)
        {
            EXPECT_EQ(own[i].deck, d);
            EXPECT_EQ(own[i].stem, expected[i].stem);
            EXPECT_EQ(own[i].direction.azimuth, expected[i].direction.azimuth);
        }
    }
    EXPECT_FLOAT_EQ(dualview::blobsFor(inputs[1], 1)[1].direction.azimuth, -45.0f);
    EXPECT_TRUE(dualview::blobsFor(dualview::DeckInput{}, 0).empty()) << "an empty deck: none";
}

// One key size for every tile (mockup play-tiles, 2026-12-12): a tile holds two key columns and its rows of
// keys, with the one gap between them and as padding; the key's size is the layout's, a share of the line and
// of the column, never a pixel value.
TEST(DualView, EveryTileHoldsTwoKeyColumnsOfOneKeySize)
{
    for (const auto size : sizes)
    {
        const Rect page(0, 0, size.width, size.height);
        const auto l = dualview::layoutFor(page, line);
        EXPECT_GT(l.keyWidth, 0) << size.width;
        EXPECT_EQ(l.keyHeight, juce::roundToInt(dualview::keyLines * line)) << size.width;
        for (int d = 0; d < dualview::decks; ++d)
        {
            const auto& deck = l.deck[(size_t)d];
            for (const auto* tile : {&deck.shotTile, &deck.hotTile, &deck.pitchTile, &deck.playTile})
            {
                EXPECT_EQ(tile->getWidth(), 2 * l.keyWidth + 3 * l.gap) << "two keys, the gap between and each side";
                EXPECT_EQ(tile->getHeight(), 4 * l.keyHeight + 5 * l.gap) << "four rows";
            }
        }
    }
}


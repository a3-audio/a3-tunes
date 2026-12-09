// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "ui/DualView.h"

#include <gtest/gtest.h>

#include <cmath>

namespace
{
using Rect = juce::Rectangle<int>;

// The page under the bars at the laptop's window sizes (the tab row, the status line, the transport
// and the shot keys take the rest), and one font line.
struct Size
{
    int width, height;
};
const Size sizes[] = {{1366, 598}, {1440, 730}, {1920, 920}};
constexpr int line = 24;

std::vector<Rect> all(const dualview::Layout& l)
{
    std::vector<Rect> out;
    for (int d = 0; d < dualview::decks; ++d)
        out.insert(out.end(), {l.header[d], l.pads[d], l.laneControls[d], l.strip[d], l.overview[d], l.shots[d],
                               l.tempo[d], l.sphere[d]});
    out.push_back(l.mixer); // the deck channels lie in it
    return out;
}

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

TEST(DualView, EverythingLiesInThePageAndNothingOverlaps)
{
    for (const auto size : sizes)
    {
        const Rect page(0, 0, size.width, size.height);
        const auto l = dualview::layoutFor(page, line);
        const auto rects = all(l);
        for (size_t i = 0; i < rects.size(); ++i)
        {
            EXPECT_FALSE(rects[i].isEmpty()) << i << " at " << size.width;
            EXPECT_TRUE(page.contains(rects[i])) << i << " at " << size.width;
            for (size_t j = i + 1; j < rects.size(); ++j)
                EXPECT_FALSE(rects[i].intersects(rects[j])) << i << "/" << j << " at " << size.width;
        }
    }
}

TEST(DualView, TheDecksSitLeftAndRightOfTheMiddleAndAreAsWideAsEachOther)
{
    for (const auto size : sizes)
    {
        const auto l = dualview::layoutFor({0, 0, size.width, size.height}, line);
        ASSERT_FALSE(l.deck[0].isEmpty());
        ASSERT_FALSE(l.middle.isEmpty());
        EXPECT_LE(l.deck[0].getRight(), l.middle.getX());
        EXPECT_LE(l.middle.getRight(), l.deck[1].getX());
        EXPECT_NEAR(l.deck[0].getWidth(), l.deck[1].getWidth(), 1) << size.width;
        for (int d = 0; d < dualview::decks; ++d)
            for (const auto& part : {l.header[d], l.pads[d], l.strip[d], l.overview[d]})
                EXPECT_TRUE(l.deck[d].contains(part));
    }
}

// Two spheres now (one a deck): TwoSpheresSideBySideEachWithItsChannelUnderIt says the rest.
TEST(DualView, TheSpheresAreSquareAndCentredInThePage)
{
    for (const auto size : sizes)
    {
        const Rect page(0, 0, size.width, size.height);
        const auto l = dualview::layoutFor(page, line);
        const auto both = l.sphere[0].getUnion(l.sphere[1]);
        EXPECT_EQ(l.sphere[0].getWidth(), l.sphere[0].getHeight()) << size.width;
        EXPECT_NEAR(both.getCentreX(), page.getCentreX(), 1) << size.width;
        EXPECT_TRUE(l.middle.contains(both));
    }
}

TEST(DualView, TheDeskKeepsRoomUnderTheSphereAndTheStripsKeepTheirHeight)
{
    for (const auto size : sizes)
    {
        const auto l = dualview::layoutFor({0, 0, size.width, size.height}, line);
        EXPECT_GE(l.mixer.getHeight(), size.height * 4 / 10) << size.width;
        EXPECT_GE(l.mixer.getWidth(), size.width / 4) << size.width;
        EXPECT_TRUE(l.middle.contains(l.mixer));
        EXPECT_LE(l.sphere[0].getBottom(), l.mixer.getY());
        EXPECT_LE(l.sphere[1].getBottom(), l.mixer.getY());
        for (int d = 0; d < dualview::decks; ++d)
        {
            EXPECT_GE(l.strip[d].getHeight(), size.height * 4 / 10) << "deck " << d;
            EXPECT_GE(l.strip[d].getWidth() + l.laneControls[d].getWidth(), size.width / 3) << "deck " << d;
            EXPECT_LT(l.overview[d].getHeight(), l.strip[d].getHeight());
            EXPECT_LE(l.header[d].getBottom(), l.pads[d].getY());
            EXPECT_LE(l.pads[d].getBottom(), l.strip[d].getY());
            EXPECT_LE(l.strip[d].getBottom(), l.overview[d].getY());
        }
    }
}

TEST(DualView, EveryRectIsAShareOfWhatItHangsOn)
{
    // The same page at twice the size, a line twice as tall: every rect doubles (to a pixel or two).
    const auto small = dualview::layoutFor({0, 0, 1000, 600}, 20);
    const auto big = dualview::layoutFor({0, 0, 2000, 1200}, 40);
    const auto a = all(small), b = all(big);
    ASSERT_EQ(a.size(), b.size());
    for (const auto& r : a)
        ASSERT_FALSE(r.isEmpty()) << "a layout of nothing scales trivially";
    for (size_t i = 0; i < a.size(); ++i)
    {
        EXPECT_NEAR(a[i].getX() * 2, b[i].getX(), 3) << i;
        EXPECT_NEAR(a[i].getY() * 2, b[i].getY(), 3) << i;
        EXPECT_NEAR(a[i].getWidth() * 2, b[i].getWidth(), 3) << i;
        EXPECT_NEAR(a[i].getHeight() * 2, b[i].getHeight(), 3) << i;
    }
}

TEST(DualView, HeaderAndPadRowsAreLinesTall)
{
    const auto l = dualview::layoutFor({0, 0, 1440, 730}, line);
    EXPECT_NEAR(l.header[0].getHeight(), dualview::deckHeaderLines * line, 3);
    EXPECT_NEAR(l.pads[1].getHeight(), dualview::hotCuePadLines * line, 3);
}

TEST(DualView, AnOffsetPageMovesEverythingWithIt)
{
    const auto at0 = dualview::layoutFor({0, 0, 1366, 598}, line);
    const auto moved = dualview::layoutFor({10, 200, 1366, 598}, line);
    EXPECT_EQ(moved.sphere[1], at0.sphere[1].translated(10, 200));
    EXPECT_EQ(moved.strip[1], at0.strip[1].translated(10, 200));
}

// ---- the PLAY page's layouts: DECKS | SPLIT | BROWSE (the library under the decks) ---------------

namespace
{
// The pages SPLIT and BROWSE get: the shot keys' row is not shown there, so a little taller.
const Size browserSizes[] = {{1366, 630}, {1440, 762}, {1920, 942}};

std::vector<Rect> shown(const dualview::Layout& l)
{
    std::vector<Rect> out;
    for (const auto& r : all(l))
        if (!r.isEmpty())
            out.push_back(r);
    if (!l.browser.isEmpty())
        out.push_back(l.browser);
    return out;
}

void expectInThePageWithoutOverlap(const dualview::Layout& l, Rect page, const char* what)
{
    const auto rects = shown(l);
    for (size_t i = 0; i < rects.size(); ++i)
    {
        EXPECT_TRUE(page.contains(rects[i])) << what << " " << i << " at " << page.getWidth();
        for (size_t j = i + 1; j < rects.size(); ++j)
            EXPECT_FALSE(rects[i].intersects(rects[j])) << what << " " << i << "/" << j << " at " << page.getWidth();
    }
}
} // namespace

TEST(DualView, DecksIsThePageAsItWasWithoutABrowser)
{
    for (const auto size : sizes)
    {
        const Rect page(0, 0, size.width, size.height);
        const auto before = dualview::layoutFor(page, line);
        const auto decks = dualview::layoutFor(page, line, PlayLayout::decks);
        EXPECT_TRUE(decks.browser.isEmpty());
        EXPECT_EQ(all(before), all(decks)) << size.width;
    }
}

TEST(DualView, SplitPutsTheBrowserUnderTheDecksAndKeepsTheSphereAndTheDesk)
{
    for (const auto size : browserSizes)
    {
        const Rect page(0, 0, size.width, size.height);
        const auto l = dualview::layoutFor(page, line, PlayLayout::split);
        expectInThePageWithoutOverlap(l, page, "split");
        ASSERT_FALSE(l.browser.isEmpty());
        EXPECT_FALSE(l.sphere[0].isEmpty()) << "the spheres stay";
        EXPECT_EQ(l.sphere[1].getWidth(), l.sphere[1].getHeight());
        EXPECT_FALSE(l.mixer.isEmpty()) << "the desk stays";
        for (int d = 0; d < dualview::decks; ++d)
        {
            for (const auto& part : {l.header[d], l.pads[d], l.strip[d], l.overview[d]})
            {
                EXPECT_FALSE(part.isEmpty()) << d;
                EXPECT_LE(part.getBottom(), l.browser.getY()) << "the decks above the browser";
            }
            EXPECT_LE(l.strip[d].getBottom(), l.overview[d].getY());
        }
        EXPECT_LE(l.mixer.getBottom(), l.browser.getY());
        // The band is short: the spheres sit left of the desk, so the desk keeps the band's height
        // (stacked, its captions overlapped at 1366x768).
        EXPECT_LE(l.sphere[0].getRight(), l.mixer.getX()) << size.width;
        EXPECT_GE(l.mixer.getHeight(), size.height * 35 / 100) << size.width;
        EXPECT_GE(l.sphere[1].getWidth(), size.width / 12) << "big enough for four blobs, " << size.width;
        EXPECT_TRUE(l.middle.contains(l.sphere[1]) && l.middle.contains(l.mixer));
        EXPECT_GE(l.browser.getWidth(), size.width * 95 / 100) << "across the page";
        EXPECT_GE(l.browser.getHeight(), size.height / 2) << "the library gets the larger part";
    }
}

// About 52 px a stem lane at 1080p (the mockup), the strip's bar row (9 %) above four lanes.
TEST(DualView, SplitShrinksTheLanesToAboutTwoLinesAt1080p)
{
    const auto l = dualview::layoutFor({0, 0, 1920, 942}, 26, PlayLayout::split);
    const auto decks = dualview::layoutFor({0, 0, 1920, 942}, 26, PlayLayout::decks);
    const auto lane = (double)l.strip[0].getHeight() * 0.91 / 4.0;
    EXPECT_NEAR(lane, 52.0, 8.0);
    EXPECT_LT(l.strip[0].getHeight(), decks.strip[0].getHeight() / 2);
    EXPECT_EQ(l.strip[0].getHeight(), l.strip[1].getHeight());
}

TEST(DualView, BrowseKeepsHeadersPadsAndOverviewsAndGivesTheBrowserTheRest)
{
    for (const auto size : browserSizes)
    {
        const Rect page(0, 0, size.width, size.height);
        const auto l = dualview::layoutFor(page, line, PlayLayout::browse);
        expectInThePageWithoutOverlap(l, page, "browse");
        EXPECT_TRUE(l.sphere[0].isEmpty() && l.sphere[1].isEmpty()) << "the spheres step aside";
        EXPECT_TRUE(l.mixer.isEmpty()) << "and the desk";
        ASSERT_FALSE(l.browser.isEmpty());
        for (int d = 0; d < dualview::decks; ++d)
        {
            EXPECT_TRUE(l.strip[d].isEmpty()) << "no lanes, " << d;
            EXPECT_FALSE(l.header[d].isEmpty());
            EXPECT_FALSE(l.pads[d].isEmpty());
            EXPECT_FALSE(l.overview[d].isEmpty());
            EXPECT_LE(l.header[d].getBottom(), l.pads[d].getY());
            EXPECT_LE(l.pads[d].getBottom(), l.overview[d].getY());
            EXPECT_LE(l.overview[d].getBottom(), l.browser.getY());
            EXPECT_GE(l.header[d].getWidth(), size.width * 45 / 100) << "half the page each";
        }
        EXPECT_LE(l.header[0].getRight(), l.header[1].getX());
        EXPECT_NEAR(l.header[0].getWidth(), l.header[1].getWidth(), 1);
        EXPECT_GE(l.browser.getHeight(), size.height * 7 / 10) << size.width;
        EXPECT_GE(l.browser.getWidth(), size.width * 95 / 100);
    }
}

TEST(DualView, SplitAndBrowseAreSharesOfWhatTheyHangOn)
{
    for (const auto layout : {PlayLayout::split, PlayLayout::browse})
    {
        const auto small = dualview::layoutFor({0, 0, 1000, 600}, 20, layout);
        const auto big = dualview::layoutFor({0, 0, 2000, 1200}, 40, layout);
        const auto a = shown(small), b = shown(big);
        ASSERT_EQ(a.size(), b.size());
        for (size_t i = 0; i < a.size(); ++i)
        {
            EXPECT_NEAR(a[i].getX() * 2, b[i].getX(), 3) << i;
            EXPECT_NEAR(a[i].getY() * 2, b[i].getY(), 3) << i;
            EXPECT_NEAR(a[i].getWidth() * 2, b[i].getWidth(), 3) << i;
            EXPECT_NEAR(a[i].getHeight() * 2, b[i].getHeight(), 3) << i;
        }
    }
}

// A track dropped on a deck: its header, pads, lanes or overview; the middle and the browser are no deck.
TEST(DualView, ThePointsOfADecksColumnBelongToThatDeck)
{
    for (const auto layout : playlayout::all)
    {
        const auto l = dualview::layoutFor({0, 0, 1440, 762}, line, layout);
        EXPECT_EQ(dualview::deckAt(l, l.header[0].getCentre()), 0);
        EXPECT_EQ(dualview::deckAt(l, l.pads[1].getCentre()), 1);
        EXPECT_EQ(dualview::deckAt(l, l.overview[1].getCentre()), 1);
        if (!l.strip[0].isEmpty())
            EXPECT_EQ(dualview::deckAt(l, l.strip[0].getCentre()), 0);
        if (!l.sphere[0].isEmpty())
            EXPECT_EQ(dualview::deckAt(l, l.sphere[0].getCentre()), -1);
        if (!l.browser.isEmpty())
            EXPECT_EQ(dualview::deckAt(l, l.browser.getCentre()), -1);
    }
}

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
// column wide; the deck's own row of 3D event keys under its overview, lines tall.
TEST(DualView, EachDeckHasItsLaneControlsAndItsEventKeysUnderItsOverview)
{
    for (const auto size : sizes)
    {
        const auto l = dualview::layoutFor({0, 0, size.width, size.height}, line);
        for (int d = 0; d < dualview::decks; ++d)
        {
            const auto where = juce::String(size.width) + " deck " + juce::String(d);
            ASSERT_FALSE(l.laneControls[d].isEmpty()) << where;
            ASSERT_FALSE(l.shots[d].isEmpty()) << where;
            EXPECT_TRUE(l.deck[d].contains(l.laneControls[d])) << where;
            EXPECT_TRUE(l.deck[d].contains(l.shots[d])) << where;
            EXPECT_EQ(l.laneControls[d].getRight(), l.strip[d].getX()) << "right beside the lanes, " << where;
            EXPECT_EQ(l.laneControls[d].getY(), l.strip[d].getY()) << where;
            EXPECT_EQ(l.laneControls[d].getHeight(), l.strip[d].getHeight()) << where;
            EXPECT_NEAR(l.laneControls[d].getWidth(), dualview::laneControlsShare * l.deck[d].getWidth(), 1) << where;
            EXPECT_LE(l.overview[d].getBottom(), l.shots[d].getY()) << "under the overview, " << where;
            EXPECT_EQ(l.shots[d].getX(), l.deck[d].getX()) << where;
            EXPECT_EQ(l.shots[d].getWidth(), l.deck[d].getWidth()) << "across the deck's column, " << where;
            EXPECT_NEAR(l.shots[d].getHeight(), dualview::deckShotLines * line, 1) << where;
        }
    }
}

// DECKS (mockup play-tempo-row, 2026-12-09): per deck its tempo row (SYNC, MASTER, KEY, range, fader,
// RESET, BPM) at the bottom of its column, right under its 3D event keys, across the column, lines tall. The
// sizes are the pages under the bars of the 1366x768, 1440x900 and 1920x1080 windows.
TEST(DualView, EachDeckHasItsTempoRowUnderItsEventKeys)
{
    for (const auto size : sizes)
    {
        const auto l = dualview::layoutFor({0, 0, size.width, size.height}, line);
        const auto gap = juce::roundToInt((float)line * dualview::pageGapLines);
        for (int d = 0; d < dualview::decks; ++d)
        {
            const auto where = juce::String(size.width) + "x" + juce::String(size.height) + " deck " + juce::String(d);
            ASSERT_FALSE(l.tempo[d].isEmpty()) << where;
            EXPECT_TRUE(l.deck[d].contains(l.tempo[d])) << where;
            EXPECT_EQ(l.tempo[d].getX(), l.deck[d].getX()) << where;
            EXPECT_EQ(l.tempo[d].getWidth(), l.deck[d].getWidth()) << "across the deck's column, " << where;
            EXPECT_EQ(l.tempo[d].getBottom(), l.deck[d].getBottom()) << "at the column's foot, " << where;
            EXPECT_EQ(l.tempo[d].getY(), l.shots[d].getBottom() + gap) << "right under the event keys, " << where;
            EXPECT_NEAR(l.tempo[d].getHeight(), dualview::deckTempoLines * line, 1) << where;
            EXPECT_FALSE(l.tempo[d].intersects(l.shots[d])) << where;
        }
        EXPECT_EQ(l.tempo[0].getY(), l.tempo[1].getY()) << "the two rows level";
    }
    // Two lines of its own (2026-12-09): the keys and the readout at their single-line size, the fader under them.
    EXPECT_FLOAT_EQ(dualview::deckTempoLines, dualview::deckTempoKeyLines + dualview::deckTempoFaderLines);
    EXPECT_FLOAT_EQ(dualview::deckTempoKeyLines, 2.0f) << "the keys as tall as on the single line";
    EXPECT_GE(dualview::deckTempoFaderLines, 1.0f) << "a finger's line for the fader";
}

// DECKS: one sphere per deck, square, A left of B, side by side at the top of the middle; under each its
// channel of the desk, as wide as the sphere and right under it.
TEST(DualView, TwoSpheresSideBySideEachWithItsChannelUnderIt)
{
    for (const auto size : sizes)
    {
        const Rect page(0, 0, size.width, size.height);
        const auto l = dualview::layoutFor(page, line);
        EXPECT_LE(l.sphere[0].getRight(), l.sphere[1].getX()) << "A left of B, " << size.width;
        EXPECT_EQ(l.sphere[0].getY(), l.sphere[1].getY());
        EXPECT_EQ(l.sphere[0].getWidth(), l.sphere[1].getWidth());
        EXPECT_NEAR((l.sphere[0].getX() + l.sphere[1].getRight()) / 2, page.getCentreX(), 2) << "the pair centred";
        for (int d = 0; d < dualview::decks; ++d)
        {
            EXPECT_EQ(l.sphere[d].getWidth(), l.sphere[d].getHeight()) << size.width;
            EXPECT_TRUE(l.middle.contains(l.sphere[d]));
            EXPECT_GE(l.sphere[d].getWidth(), size.width / 8) << "big enough to read four blobs, " << size.width;
            EXPECT_EQ(l.deskChannel[d].getX(), l.sphere[d].getX()) << size.width;
            EXPECT_EQ(l.deskChannel[d].getWidth(), l.sphere[d].getWidth()) << "as wide as its sphere";
            EXPECT_GE(l.deskChannel[d].getY(), l.sphere[d].getBottom());
            EXPECT_LE(l.deskChannel[d].getY() - l.sphere[d].getBottom(), line) << "right under it";
            EXPECT_TRUE(l.mixer.contains(l.deskChannel[d]));
        }
        EXPECT_EQ(l.mixer, l.deskChannel[0].getUnion(l.deskChannel[1]));
    }
}

// SPLIT: no event keys (the library takes the room), the lanes' controls a little wider (pot, M and S
// side by side in a short lane), the two spheres one over the other left of the desk.
TEST(DualView, SplitLinesTheControlsUpAndStacksTheSpheres)
{
    for (const auto size : browserSizes)
    {
        const auto l = dualview::layoutFor({0, 0, size.width, size.height}, line, PlayLayout::split);
        for (int d = 0; d < dualview::decks; ++d)
        {
            EXPECT_TRUE(l.shots[d].isEmpty()) << "no event keys in SPLIT";
            EXPECT_TRUE(l.tempo[d].isEmpty()) << "no tempo row in SPLIT";
            ASSERT_FALSE(l.laneControls[d].isEmpty());
            EXPECT_EQ(l.laneControls[d].getRight(), l.strip[d].getX());
            EXPECT_NEAR(l.laneControls[d].getWidth(), dualview::splitLaneControlsShare * l.deck[d].getWidth(), 1);
            EXPECT_EQ(l.sphere[d].getWidth(), l.sphere[d].getHeight());
            EXPECT_LE(l.sphere[d].getRight(), l.mixer.getX()) << size.width;
            EXPECT_TRUE(l.middle.contains(l.sphere[d]));
        }
        EXPECT_LE(l.sphere[0].getBottom(), l.sphere[1].getY()) << "A over B";
        EXPECT_EQ(l.mixer, l.deskChannel[0].getUnion(l.deskChannel[1]));
        EXPECT_LE(l.deskChannel[0].getRight(), l.deskChannel[1].getX());
    }
}

TEST(DualView, BrowseHasNoLaneControlsEventKeysOrSpheres)
{
    const auto l = dualview::layoutFor({0, 0, 1366, 630}, line, PlayLayout::browse);
    for (int d = 0; d < dualview::decks; ++d)
        for (const auto& r : {l.laneControls[d], l.shots[d], l.tempo[d], l.sphere[d], l.deskChannel[d]})
            EXPECT_TRUE(r.isEmpty());
}

// Each deck's sphere shows its own stems only: what blobsFor gives both, split by deck.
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

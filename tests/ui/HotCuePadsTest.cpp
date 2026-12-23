// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "ui/HotCuePads.h"

#include <gtest/gtest.h>

TEST(HotCuePads, EightPadsAfterDeleteAcrossTheRowWithoutOverlap)
{
    HotCuePads pads("A");
    pads.setSize(900, 40);
    auto previous = pads.deleteArea();
    EXPECT_GT(previous.getWidth(), pads.padArea(0).getWidth()) << "DELETE is a wider key";
    for (int pad = 0; pad < HotCues::pads; ++pad)
    {
        const auto area = pads.padArea(pad);
        EXPECT_GT(area.getX(), previous.getRight()) << "pad " << pad;
        EXPECT_GE(area.getWidth(), 20);
        previous = area;
    }
    EXPECT_LE(previous.getRight(), pads.getWidth());
}

TEST(HotCuePads, ShowsSetPadsWithTheirColourAndTime)
{
    HotCuePads pads("A");
    pads.setSize(900, 40);
    a3t::Cue cue;
    cue.kind = a3t::Cue::Kind::hot;
    cue.slot = 2;
    cue.time = 83.4;
    cue.colour = "#ff0000";
    HotCues hot({cue});
    pads.show(hot, true);
    EXPECT_TRUE(pads.padSet(2));
    EXPECT_FALSE(pads.padSet(1));
    EXPECT_EQ(pads.padColour(2), juce::Colour(0xffff0000));
    EXPECT_EQ(pads.padText(2), "C 1:23");
    EXPECT_EQ(pads.padText(1), "B");
    EXPECT_FALSE(pads.deleteLit());
    hot.setDeleteArmed(true);
    pads.show(hot, true);
    EXPECT_TRUE(pads.deleteLit());
}

TEST(HotCuePads, ClicksSayWhichPadOrDelete)
{
    HotCuePads pads("B");
    pads.setSize(900, 40);
    pads.show({}, true);
    std::vector<int> pressed;
    int deletes = 0;
    pads.onPad = [&](int pad) { pressed.push_back(pad); };
    pads.onDelete = [&] { ++deletes; };
    pads.clickAt(pads.padArea(5).getCentre().toFloat());
    pads.clickAt(pads.deleteArea().getCentre().toFloat());
    pads.clickAt({pads.padArea(0).getRight() + 0.0f, 20.0f}); // in the gap
    EXPECT_EQ(pressed, std::vector<int>({5}));
    EXPECT_EQ(deletes, 1);
}

TEST(HotCuePads, AnEmptyDeckTakesNoPress)
{
    HotCuePads pads("A");
    pads.setSize(900, 40);
    pads.show({}, false);
    int presses = 0;
    pads.onPad = [&](int) { ++presses; };
    pads.onDelete = [&] { ++presses; };
    pads.pressPad(0);
    pads.pressDelete();
    EXPECT_EQ(presses, 0);
    EXPECT_FALSE(pads.enabled());
}

TEST(HotCuePads, PaintsAFilledPadInItsColour)
{
    HotCuePads pads("A");
    pads.setSize(900, 60);
    a3t::Cue cue;
    cue.kind = a3t::Cue::Kind::hot;
    cue.slot = 4;
    cue.time = 1.0;
    cue.colour = "#2040ff";
    pads.show(HotCues({cue}), true);
    const auto image = pads.createComponentSnapshot(pads.getLocalBounds());
    const auto inside = pads.padArea(4).getBottomRight() - juce::Point<int>(6, 6); // clear of the text
    const auto colour = image.getPixelAt(inside.x, inside.y);
    EXPECT_GT(colour.getBlue(), colour.getRed() + 60);
    const auto empty = image.getPixelAt(pads.padArea(3).getRight() - 6, pads.padArea(3).getBottom() - 6);
    EXPECT_LT(empty.getBlue(), 80);
}

// In the dual view a deck's row is under half the page wide: a pad is then hardly wider than tall,
// and its letter and its time must not write over one another.
TEST(HotCuePads, TheLetterAndTheTimeOfASetPadNeverShareARectAndFitTheirPad)
{
    a3t::Cue cue;
    cue.kind = a3t::Cue::Kind::hot;
    cue.slot = 0;
    cue.time = 683.0; // 11:23: the longest time
    HotCues hot({cue});
    for (const auto size : {juce::Point<int>{900, 40}, juce::Point<int>{470, 41}, juce::Point<int>{640, 44}})
    {
        HotCuePads pads("A");
        pads.setSize(size.x, size.y);
        pads.show(hot, true);
        const auto pad = pads.padArea(0);
        EXPECT_FALSE(pads.letterArea(0).isEmpty());
        EXPECT_FALSE(pads.timeArea(0).isEmpty());
        EXPECT_FALSE(pads.letterArea(0).intersects(pads.timeArea(0))) << size.x;
        EXPECT_TRUE(pad.contains(pads.letterArea(0))) << size.x;
        EXPECT_TRUE(pad.contains(pads.timeArea(0))) << size.x;
        const auto timeFont = juce::FontOptions((float)pads.getHeight() * 0.32f);
        const auto text = pads.padText(0).fromFirstOccurrenceOf(" ", false, false);
        EXPECT_LE(juce::GlyphArrangement::getStringWidth(juce::Font(timeFont), text), (float)pads.timeArea(0).getWidth())
            << "the time fits its area at " << size.x;
    }
}

// DELETE's label fits its key at every row size (it read "DELE" at 1366x768), and it is a key's label, smaller
// than the pads' letters (mockup play-mirrored).
TEST(HotCuePads, TheDeleteLabelFitsItsKey)
{
    for (const auto size : {juce::Point<int>{900, 40}, juce::Point<int>{652, 52}, juce::Point<int>{470, 41}})
    {
        HotCuePads pads("A");
        pads.setSize(size.x, size.y);
        const auto font = pads.deleteFont();
        EXPECT_LE(juce::GlyphArrangement::getStringWidth(juce::Font(font), "DELETE"), (float)pads.deleteArea().getWidth() * 0.9f)
            << size.x;
        EXPECT_LT(font.getHeight(), (float)size.y * 0.5f) << "below the pad letters, " << size.x;
    }
}

// Deck B mirrored (mockup play-mirrored): DELETE outermost, at the right end; the pads A to H still left to right.
TEST(HotCuePads, MirroredDeleteIsAtTheRightAndThePadsStillRunAToH)
{
    HotCuePads a("A"), b("B");
    b.setMirrored(true);
    for (auto* pads : {&a, &b})
        pads->setSize(900, 40);
    EXPECT_LT(a.deleteArea().getRight(), a.padArea(0).getX()) << "A: DELETE at the left (outermost)";
    EXPECT_GT(b.deleteArea().getX(), b.padArea(HotCues::pads - 1).getRight()) << "B: at the right";
    for (int pad = 1; pad < HotCues::pads; ++pad)
        EXPECT_GT(b.padArea(pad).getX(), b.padArea(pad - 1).getRight()) << "A to H left to right, " << pad;
    EXPECT_EQ(b.deleteArea().getWidth(), a.deleteArea().getWidth());
    EXPECT_EQ(b.deleteArea().getX(), 900 - a.deleteArea().getRight()) << "the mirror image";
}

// PLAY's HOTCUE tile (mockup play-tiles, 2026-12-12): the eight pads in two columns of four rows, each the one key
// size of every tile, with the gap between and around them; no DELETE key (SHIFT and a pad deletes).
TEST(HotCuePads, InATileTheEightPadsFillTwoColumnsOfFourRowsAndThereIsNoDeleteKey)
{
    HotCuePads pads("A");
    constexpr int keyW = 68, keyH = 38, gap = 6;
    pads.setSize(2 * keyW + 3 * gap, 4 * keyH + 5 * gap);
    pads.setTileGrid(keyW, keyH, gap);
    EXPECT_TRUE(pads.deleteArea().isEmpty());
    for (int pad = 0; pad < HotCues::pads; ++pad)
    {
        const auto area = pads.padArea(pad);
        EXPECT_EQ(area.getWidth(), keyW) << pad;
        EXPECT_EQ(area.getHeight(), keyH) << pad;
        EXPECT_EQ(area.getX(), gap + (pad % 2) * (keyW + gap)) << "A B / C D / E F / G H, " << pad;
        EXPECT_EQ(area.getY(), gap + (pad / 2) * (keyH + gap)) << pad;
        EXPECT_TRUE(pads.getLocalBounds().contains(area)) << pad;
    }
}

namespace
{
HotCues cueAt(int slot, double seconds)
{
    a3t::Cue cue;
    cue.kind = a3t::Cue::Kind::hot;
    cue.slot = slot;
    cue.time = seconds;
    return HotCues({cue});
}
} // namespace

// Over BEAT JUMP a pad is 23 px high (computed for the layout's three sizes): letter and time side by side in it. A time
// that finds no room is left out, never cut: the letter alone names the pad.
TEST(HotCuePads, ALowPadHasItsTimeBesideItsLetterOrNone)
{
    constexpr int padH = 23, gap = 7;
    for (const auto keyW : {43, 46, 67})
    {
        HotCuePads pads("A");
        pads.setSize(2 * keyW + 3 * gap, 4 * padH + 5 * gap);
        pads.setTileGrid(keyW, padH, gap);
        for (const auto seconds : {15.0, 754.0}) // 0:15, 12:34
        {
            pads.show(cueAt(7, seconds), true);
            const auto letter = pads.letterArea(7), time = pads.timeArea(7);
            EXPECT_EQ(letter.getY(), time.getY()) << "one line, " << keyW;
            EXPECT_LE(letter.getRight(), time.getX()) << keyW;
            EXPECT_TRUE(pads.padArea(7).contains(time)) << keyW;
            EXPECT_TRUE(pads.timeFits(7)) << keyW << ": " << pads.padText(7);
        }
    }
    HotCuePads narrow("A");
    narrow.setSize(49, 127);
    narrow.setTileGrid(14, padH, gap);
    narrow.show(cueAt(7, 754.0), true);
    EXPECT_FALSE(narrow.timeFits(7));
    const auto image = narrow.createComponentSnapshot(narrow.getLocalBounds());
    narrow.show(cueAt(7, 755.0), true);
    const auto other = narrow.createComponentSnapshot(narrow.getLocalBounds());
    for (int y = 0; y < image.getHeight(); ++y)
        for (int x = 0; x < image.getWidth(); ++x)
            ASSERT_EQ(image.getPixelAt(x, y), other.getPixelAt(x, y)) << "no part of a time is painted";
}

TEST(HotCuePads, InATileAPressIsAPadAndTheGapIsNothing)
{
    HotCuePads pads("A");
    pads.setSize(154, 188);
    pads.setTileGrid(68, 38, 6);
    pads.show({}, true);
    std::vector<int> pressed;
    int deletes = 0;
    pads.onPad = [&](int pad) { pressed.push_back(pad); };
    pads.onDelete = [&] { ++deletes; };
    pads.clickAt(pads.padArea(5).getCentre().toFloat());
    pads.clickAt({3.0f, 3.0f}); // the tile's padding
    pads.pressDelete();         // no DELETE key: nothing
    EXPECT_EQ(pressed, std::vector<int>({5}));
    EXPECT_EQ(deletes, 0);
}

TEST(HotCuePads, InATileASetPadIsFilledAndAnEmptyOneIsAKey)
{
    HotCuePads pads("A");
    pads.setSize(154, 188);
    pads.setTileGrid(68, 38, 6);
    a3t::Cue cue;
    cue.kind = a3t::Cue::Kind::hot;
    cue.slot = 3;
    cue.time = 1.0;
    cue.colour = "#2040ff";
    pads.show(HotCues({cue}), true);
    const auto image = pads.createComponentSnapshot(pads.getLocalBounds());
    const auto set = image.getPixelAt(pads.padArea(3).getRight() - 6, pads.padArea(3).getBottom() - 6);
    EXPECT_GT(set.getBlue(), set.getRed() + 60);
    const auto empty = image.getPixelAt(pads.padArea(2).getRight() - 6, pads.padArea(2).getBottom() - 6);
    EXPECT_LT(empty.getBlue(), 80);
}

// A named pad says its name in its tooltip (the CUE page names it); an unnamed or empty one the row's own tip.
TEST(HotCuePads, ANamedPadSaysItsNameInItsTooltip)
{
    HotCuePads pads("A");
    pads.setSize(400, 40);
    a3t::Cue cue;
    cue.kind = a3t::Cue::Kind::hot;
    cue.slot = 1;
    cue.time = 2.0;
    cue.name = "Drop";
    HotCues hot({cue});
    pads.show(hot, true);
    EXPECT_TRUE(pads.padTip(1).contains("Drop")) << pads.padTip(1);
    EXPECT_TRUE(pads.padTip(1).startsWith("B")) << pads.padTip(1);
    EXPECT_TRUE(pads.padTip(0).isEmpty()) << "an empty pad: the row's tip";
}

// The letter's ink follows the pad's colour (cueflag::inkOn): light on a dark cue colour, dark on a light one.
TEST(HotCuePads, ALetterOnADarkCueColourIsLight)
{
    HotCuePads pads("A");
    pads.setSize(900, 60);
    a3t::Cue dark;
    dark.kind = a3t::Cue::Kind::hot;
    dark.slot = 1;
    dark.time = 1.0;
    dark.colour = "#102080";
    a3t::Cue light = dark;
    light.slot = 2;
    light.colour = "#ffe600";
    pads.show(HotCues({dark, light}), true);
    const auto image = pads.createComponentSnapshot(pads.getLocalBounds());
    const auto count = [&](juce::Rectangle<int> area, auto test) {
        int n = 0;
        for (int y = area.getY(); y < area.getBottom(); ++y)
            for (int x = area.getX(); x < area.getRight(); ++x)
                if (test(image.getPixelAt(x, y)))
                    ++n;
        return n;
    };
    EXPECT_GT(count(pads.letterArea(1), [](juce::Colour c) { return c.getBrightness() > 0.7f && c.getSaturation() < 0.3f; }), 5)
        << "light ink on the dark blue";
    EXPECT_GT(count(pads.letterArea(2), [](juce::Colour c) { return c.getBrightness() < 0.25f; }), 5) << "dark ink on the yellow";
}

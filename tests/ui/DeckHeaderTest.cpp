// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "ui/DeckHeader.h"
#include "ui/DualView.h"
#include "ui/Palette.h"

#include <cmath>
#include <vector>

#include <gtest/gtest.h>

TEST(DeckHeader, ShowsWhatItIsTold)
{
    DeckHeader header("A");
    header.setSize(700, 40);
    EXPECT_EQ(header.letterText(), "A");
    EXPECT_EQ(header.titleText(), "empty");
    EXPECT_EQ(header.timeText(), "-");
    EXPECT_FALSE(header.keysEnabled()) << "nothing to play";

    DeckHeader::Shown shown;
    shown.loaded = true;
    shown.title = "Song";
    shown.seconds = 65.43;
    shown.lengthSeconds = 300.0;
    shown.playing = true;
    shown.bpm = 124.0;
    header.show(shown);
    EXPECT_EQ(header.titleText(), "Song");
    EXPECT_EQ(header.timeText(), "1:05.4 / 5:00.0");
    EXPECT_EQ(header.tempoText(), "124.0 BPM");
    EXPECT_EQ(header.playText(), "PAUSE");
    EXPECT_TRUE(header.keysEnabled());

    shown.bpm.reset();
    shown.playing = false;
    header.show(shown);
    EXPECT_EQ(header.tempoText(), "-") << "no grid, no tempo";
    EXPECT_EQ(header.playText(), "PLAY");
}

TEST(DeckHeader, KeysAndClicksSayWhatWasPressed)
{
    DeckHeader header("B");
    header.setSize(700, 40);
    int plays = 0, cues = 0, selects = 0;
    header.onPlay = [&] { ++plays; };
    header.onCue = [&](bool down) { cues += down ? 1 : 0; };
    header.onSelect = [&] { ++selects; };
    header.pressPlay();
    header.pressCue();
    header.pressSelect();
    EXPECT_EQ(plays, 1);
    EXPECT_EQ(cues, 1);
    EXPECT_EQ(selects, 1);

    // A click on the title (not a key) selects the deck; one on a key is that key.
    header.clickAt({header.getWidth() * 0.3f, header.getHeight() * 0.5f});
    EXPECT_EQ(selects, 2);
    header.clickAt(header.playArea().getCentre().toFloat());
    EXPECT_EQ(plays, 2);
    EXPECT_EQ(selects, 2) << "a key press does not also select";
}

// EDIT's deck bar has PLAY and CUE too: the same lights, and CUE's press and release.
TEST(DeckHeader, ItsKeysShowTheLampsAndCueIsHeld)
{
    DeckHeader header("B");
    header.setVisible(true);
    header.setSize(700, 40);
    DeckHeader::Shown shown;
    shown.loaded = true;
    header.show(shown);
    const auto faceOf = [&](juce::Rectangle<int> key) {
        return header.createComponentSnapshot(header.getLocalBounds()).getPixelAt(key.getX() + 6, key.getCentreY());
    };
    header.showLamps({cuelight::CueLight::steady, cuelight::CueLight::blink, true});
    EXPECT_NEAR(faceOf(header.playArea()).getHue(), palette::play.getHue(), 0.04f);
    EXPECT_NEAR(faceOf(header.cueArea()).getHue(), palette::cue.getHue(), 0.04f);
    EXPECT_GT(faceOf(header.cueArea()).getSaturation(), 0.45f);
    header.showLamps({cuelight::CueLight::steady, cuelight::CueLight::blink, false});
    EXPECT_GT(faceOf(header.playArea()).getSaturation(), 0.45f);
    EXPECT_LT(faceOf(header.cueArea()).getSaturation(), 0.2f);

    std::vector<bool> edges;
    header.onCue = [&edges](bool down) { edges.push_back(down); };
    auto* cue = dynamic_cast<juce::Button*>(header.getComponentAt(header.cueArea().getCentre()));
    ASSERT_NE(cue, nullptr);
    cue->setState(juce::Button::buttonDown);
    header.setTitleBar(true); // the page changes: LIVE's header has no keys
    EXPECT_EQ(edges, (std::vector<bool>{true, false}));
}

TEST(DeckHeader, TheSelectedOneIsMarked)
{
    DeckHeader header("A");
    EXPECT_FALSE(header.selected());
    header.setSelected(true);
    EXPECT_TRUE(header.selected());
}

TEST(DeckHeader, TheClockIsMinutesSecondsTenths)
{
    EXPECT_EQ(DeckHeader::clock(0.0), "0:00.0");
    EXPECT_EQ(DeckHeader::clock(9.96), "0:09.9");
    EXPECT_EQ(DeckHeader::clock(600.0), "10:00.0");
    EXPECT_EQ(DeckHeader::clock(-1.0), "0:00.0");
}

// In the dual view a header is under half the page wide: the time and the tempo stack, so none of
// the three texts is cut and the title keeps room. The sizes are the dual view's own, at the laptop's
// windows and a 24 pixel line.
TEST(DeckHeader, TheDualViewsHeadersCutNoText)
{
    for (const auto page : {juce::Rectangle<int>{0, 0, 1366, 742}, juce::Rectangle<int>{0, 0, 1440, 874},
                            juce::Rectangle<int>{0, 0, 1920, 1054}})
    {
        const auto area = dualview::layoutFor(page, 24).deck[0].title;
        DeckHeader header("A");
        header.setStacked(true);
        header.setSize(area.getWidth(), area.getHeight());
        DeckHeader::Shown shown;
        shown.loaded = true;
        shown.title = "Cirez D - Glow";
        shown.seconds = 557.9;
        shown.lengthSeconds = 683.4;
        shown.bpm = 128.0;
        header.show(shown);
        const auto fits = [&](const juce::Label& label, const juce::String& text) {
            return juce::GlyphArrangement::getStringWidth(label.getFont(), text) <= (float)label.getWidth();
        };
        const auto where = juce::String(page.getWidth());
        EXPECT_TRUE(fits(header.timeLabel(), header.timeText())) << "time at " << where << ": " << header.timeText();
        EXPECT_TRUE(fits(header.tempoLabel(), header.tempoText())) << "tempo at " << where;
        EXPECT_FALSE(header.timeLabel().getBounds().intersects(header.tempoLabel().getBounds()));
        EXPECT_FALSE(header.timeLabel().getBounds().intersects(header.titleLabel().getBounds()));
        EXPECT_GE(header.titleLabel().getWidth() * 2, area.getHeight() * 3) << "the title keeps room at " << where;
        EXPECT_LE(header.timeLabel().getRight(), header.playArea().getX());
    }
}

TEST(DeckHeader, StackingIsOffByDefaultSoTheEditPageKeepsItsHeaders)
{
    DeckHeader header("A");
    header.setSize(683, 48);
    EXPECT_FALSE(header.isStacked());
    const auto before = header.timeLabel().getBounds();
    header.setStacked(true);
    EXPECT_NE(header.timeLabel().getBounds(), before);
    header.setStacked(false);
    EXPECT_EQ(header.timeLabel().getBounds(), before);
}

namespace
{
int pixelsNearColour(const juce::Image& image, juce::Rectangle<int> area, juce::Colour colour)
{
    const juce::Image::BitmapData pixels(image, juce::Image::BitmapData::readOnly);
    area = area.getIntersection(image.getBounds());
    int count = 0;
    for (int y = area.getY(); y < area.getBottom(); ++y)
        for (int x = area.getX(); x < area.getRight(); ++x)
        {
            const auto c = pixels.getPixelColour(x, y);
            if (std::abs(c.getRed() - colour.getRed()) + std::abs(c.getGreen() - colour.getGreen())
                    + std::abs(c.getBlue() - colour.getBlue()) < 40)
                ++count;
        }
    return count;
}
} // namespace

// Each deck wears its own colour everywhere (A orange, B blue): the header's letter too, whether the deck
// is selected or not.
TEST(DeckHeader, TheLetterIsInItsDecksColour)
{
    EXPECT_EQ(palette::deckA, palette::selected) << "A is orange, as its badge";
    EXPECT_EQ(palette::deckB, juce::Colour(0xff4da3ff)) << "B is the mockup's blue (play-mirrored)";
    for (const auto selected : {false, true})
    {
        DeckHeader a("A"), b("B");
        for (auto* header : {&a, &b})
        {
            header->setSize(600, 40);
            header->setSelected(selected);
        }
        const auto letter = juce::Rectangle<int>(0, 0, 48, 40).reduced(6);
        const auto imageA = a.createComponentSnapshot(a.getLocalBounds(), false, 1.0f);
        const auto imageB = b.createComponentSnapshot(b.getLocalBounds(), false, 1.0f);
        EXPECT_GT(pixelsNearColour(imageA, letter, palette::deckA), 0) << "A, selected " << selected;
        EXPECT_GT(pixelsNearColour(imageB, letter, palette::deckB), 0) << "B, selected " << selected;
        EXPECT_EQ(pixelsNearColour(imageB, letter, palette::deckA), 0) << "B is not orange, selected " << selected;
    }
}

// The PLAY page's title bar (mockup play-mirrored): the letter, the title, then time / length and the bar;
// PLAY, CUE and the tempo live in the tempo row. Deck B mirrored: its letter at the right end.
TEST(DeckHeader, TheTitleBarShowsTitleTimeAndBarAndNoKeys)
{
    DeckHeader a("A"), b("B");
    b.setMirrored(true);
    DeckHeader::Shown shown;
    shown.loaded = true;
    shown.title = "Cirez D - Glow";
    shown.seconds = 64.4;
    shown.lengthSeconds = 557.8;
    shown.beat = 4.0 * 42 + 3.2; // bar 43, its fourth beat
    for (auto* header : {&a, &b})
    {
        header->setTitleBar(true);
        header->setSize(1300, 42);
        header->show(shown);
        EXPECT_FALSE(header->tempoLabel().isVisible()) << "the tempo is the tempo row's";
        EXPECT_EQ(header->timeText(), juce::String(juce::CharPointer_UTF8("1:04.4 / 9:17.8 \xc2\xb7 bar 43.4")));
        EXPECT_TRUE(header->getLocalBounds().contains(header->titleLabel().getBounds()));
    }
    EXPECT_FALSE(a.keysShown()) << "PLAY and CUE: the tempo row's";
    EXPECT_LE(a.letterArea().getRight(), a.titleLabel().getX()) << "A: the letter first";
    EXPECT_GE(b.letterArea().getX(), b.titleLabel().getRight()) << "B: the letter at the right end";
    EXPECT_EQ(b.letterArea().getX(), 1300 - a.letterArea().getRight());
    EXPECT_EQ(DeckHeader::barText(0.0), "bar 1.1");
    EXPECT_EQ(DeckHeader::barText(7.9), "bar 2.4");
    shown.beat.reset();
    a.show(shown);
    EXPECT_EQ(a.timeText(), "1:04.4 / 9:17.8") << "no grid: no bar";
}

// The selected deck is not framed (the orange outline, the same for A and B, is gone): the header looks the same.
TEST(DeckHeader, TheSelectedDeckHasNoFrame)
{
    for (const auto* letter : {"A", "B"})
    {
        DeckHeader header(letter);
        header.setSize(600, 40);
        header.setSelected(false);
        const auto idle = header.createComponentSnapshot(header.getLocalBounds(), false, 1.0f);
        header.setSelected(true);
        const auto selected = header.createComponentSnapshot(header.getLocalBounds(), false, 1.0f);
        for (const auto& edge : {juce::Point<int>(0, 0), juce::Point<int>(599, 0), juce::Point<int>(0, 39),
                                 juce::Point<int>(599, 39), juce::Point<int>(300, 0), juce::Point<int>(300, 39)})
            EXPECT_EQ(idle.getPixelAt(edge.x, edge.y), selected.getPixelAt(edge.x, edge.y)) << letter << " " << edge.x << "," << edge.y;
    }
}

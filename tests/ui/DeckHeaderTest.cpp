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
    shown.remainingSeconds = 234.57;
    shown.playing = true;
    shown.bpm = 124.0;
    header.show(shown);
    EXPECT_EQ(header.titleText(), "Song");
    EXPECT_EQ(header.timeText(), "-3:54.5") << "the remaining time is the large one";
    EXPECT_EQ(header.sideTimeText(), "1:05.4");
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

// Stacked, a header is for a deck's width, under half the page: the time and the tempo stack, so none of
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
        shown.remainingSeconds = 683.4;
        shown.bpm = 128.0;
        header.show(shown);
        const auto fits = [&](const juce::Label& label, const juce::String& text) {
            return juce::GlyphArrangement::getStringWidth(label.getFont(), text) <= (float)label.getWidth();
        };
        const auto where = juce::String(page.getWidth());
        EXPECT_TRUE(fits(header.timeLabel(), header.timeText())) << "time at " << where << ": " << header.timeText();
        EXPECT_TRUE(fits(header.sideTimeLabel(), header.sideTimeText())) << "the other time at " << where;
        EXPECT_FALSE(header.timeLabel().getBounds().intersects(header.sideTimeLabel().getBounds())) << where;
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

namespace
{
// A deck's title bar as the PLAY page lays it out.
struct TitleBar
{
    DeckHeader header;
    dualview::TitleParts parts;

    TitleBar(int deck, juce::Point<int> page) : header(deck == 0 ? "A" : "B")
    {
        const auto area = dualview::layoutFor({0, 0, page.x, page.y}, 24).deck[deck];
        parts = area.titleParts;
        for (auto* part : {&parts.letter, &parts.name, &parts.tempo, &parts.time, &parts.modes})
            *part -= area.title.getPosition();
        header.setMirrored(deck == 1);
        header.setTitleBar(true);
        header.setSize(area.title.getWidth(), area.title.getHeight());
        header.setTitleParts(parts);
        DeckHeader::Shown shown;
        shown.loaded = true;
        shown.title = "Cirez D - Glow";
        shown.seconds = 557.9;
        shown.lengthSeconds = 683.4;
        shown.remainingSeconds = 683.4;
        shown.bpm = 128.0;
        shown.tempoChange = "+0.8%";
        shown.beat = 4.0 * 295 + 3.2; // bar 296, its fourth beat
        header.show(shown);
    }
};
} // namespace

// The PLAY page's title across the deck (mockup "Raised"): the letter, the title, the tempo and its change, the time over
// the bar, S|O; PLAY and CUE live in the tempo row. Deck B mirrored. At the laptop's sizes no text is cut.
TEST(DeckHeader, TheTitleBarShowsTitleTempoTimeBarAndTheSwitchAndNoKeys)
{
    for (const auto page : {juce::Point<int>{1366, 742}, juce::Point<int>{1440, 874}, juce::Point<int>{1920, 1054}})
        for (int deck = 0; deck < dualview::decks; ++deck)
        {
            const auto where = juce::String(page.x) + (deck == 0 ? " A" : " B");
            TitleBar bar(deck, page);
            auto& header = bar.header;
            EXPECT_FALSE(header.keysShown()) << "PLAY and CUE: the tempo row's";
            EXPECT_EQ(header.titleText(), "Cirez D - Glow");
            EXPECT_EQ(header.tempoText(), "128.0 BPM  +0.8%");
            EXPECT_EQ(header.timeText(), "-11:23.4");
            EXPECT_EQ(header.sideTimeText(), "9:17.9");
            EXPECT_EQ(header.barShown(), "bar 296.4");
            EXPECT_EQ(header.letterArea(), bar.parts.letter) << where;
            EXPECT_EQ(header.titleLabel().getBounds(), bar.parts.name) << where;
            EXPECT_EQ(header.tempoLabel().getBounds(), bar.parts.tempo) << where;
            EXPECT_EQ(header.timeLabel().getBounds().getUnion(header.barLabel().getBounds()).getUnion(header.sideTimeLabel().getBounds()),
                      bar.parts.time) << where;
            EXPECT_LE(header.timeLabel().getBottom(), header.barLabel().getY()) << "the bar under the time, " << where;
            EXPECT_LE(header.timeLabel().getBottom(), header.sideTimeLabel().getY()) << "the other time beside the bar, " << where;
            EXPECT_FALSE(header.sideTimeLabel().getBounds().intersects(header.barLabel().getBounds())) << where;
            EXPECT_TRUE(header.modeSwitch().isVisible());
            EXPECT_EQ(header.modeSwitch().getBounds(), bar.parts.modes) << where;
            for (const auto* label : {&header.titleLabel(), &header.tempoLabel(), &header.timeLabel(), &header.sideTimeLabel(),
                                      &header.barLabel()})
            {
                EXPECT_TRUE(label->isVisible());
                EXPECT_LE(juce::GlyphArrangement::getStringWidth(label->getFont(), label->getText()), (float)label->getWidth())
                    << label->getText() << " at " << where;
            }
        }
}

TEST(DeckHeader, WithoutAGridTheTitleBarHasNoBarAndNoBpm)
{
    TitleBar bar(0, {1440, 874});
    DeckHeader::Shown shown;
    shown.loaded = true;
    shown.tempoChange = "+2.0%";
    bar.header.show(shown);
    EXPECT_EQ(bar.header.barShown(), "");
    EXPECT_EQ(bar.header.tempoText(), "-  +2.0%") << "the fader still says how far";
    EXPECT_EQ(DeckHeader::barText(0.0), "bar 1.1");
    EXPECT_EQ(DeckHeader::barText(7.9), "bar 2.4");
    bar.header.setTitleBar(false);
    EXPECT_FALSE(bar.header.modeSwitch().isVisible()) << "EDIT's deck bar has no S|O";
    EXPECT_FALSE(bar.header.barLabel().isVisible());
    EXPECT_EQ(bar.header.tempoText(), "-");
}

// S|O: STEMS or ORIGINAL for its deck; the window decides, the switch shows. A click beside it selects the deck.
TEST(DeckHeader, TheSwitchTellsTheWindowStemsOrOriginal)
{
    TitleBar bar(1, {1440, 874});
    std::vector<StripMode> heard;
    bar.header.onMode = [&heard](StripMode mode) { heard.push_back(mode); };
    bar.header.showMode(true, true, StripMode::stems);
    EXPECT_FALSE(bar.header.modeSwitch().getToggleState()) << "S";
    bar.header.modeSwitch().triggerClick();
    juce::MessageManager::getInstance()->runDispatchLoopUntil(20);
    EXPECT_EQ(heard, std::vector<StripMode>({StripMode::original}));
    bar.header.showMode(true, false, StripMode::original);
    EXPECT_TRUE(bar.header.modeSwitch().getToggleState()) << "O";
    EXPECT_FALSE(bar.header.modeSwitch().isEnabled()) << "an original-only track has no stems to switch to";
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

namespace
{
int inkHeight(const juce::Image& image, juce::Rectangle<int> area, juce::Colour colour)
{
    int top = area.getBottom(), bottom = area.getY() - 1;
    for (int y = area.getY(); y < area.getBottom(); ++y)
        if (pixelsNearColour(image, area.withY(y).withHeight(1), colour) > 0)
        {
            top = std::min(top, y);
            bottom = std::max(bottom, y);
        }
    return bottom - top + 1;
}

// A press as the screen gives it: every touch arrives twice, as the touch and as the pointer X makes of it.
void touch(juce::Component& component, juce::Point<int> at)
{
    auto mouse = juce::Desktop::getInstance().getMainMouseSource();
    const auto now = juce::Time::getCurrentTime();
    const juce::MouseEvent event(mouse, at.toFloat(), juce::ModifierKeys(juce::ModifierKeys::leftButtonModifier),
                                 juce::MouseInputSource::defaultPressure, 0.0f, 0.0f, 0.0f, 0.0f, &component, &component, now,
                                 at.toFloat(), now, 1, false);
    component.mouseDown(event);
    component.mouseDown(event);
    component.mouseUp(event);
    component.mouseUp(event);
}

const DeckLamps steady{};
DeckLamps ending(decktime::Warning stage, bool beatOn)
{
    DeckLamps lamps;
    lamps.end = stage;
    lamps.beatOn = beatOn;
    return lamps;
}
} // namespace

TEST(DeckHeader, ATapOnTheTimeSwapsAndDoesNotSelect)
{
    for (const auto titleBar : {true, false})
        for (int deck = 0; deck < dualview::decks; ++deck)
        {
            TitleBar bar(deck, {1366, 742});
            auto& header = bar.header;
            header.setTitleBar(titleBar);
            int taps = 0, selects = 0;
            header.onTimeTap = [&taps] { ++taps; };
            header.onSelect = [&selects] { ++selects; };
            touch(header, header.timeLabel().getBounds().getCentre());
            EXPECT_EQ(taps, 1) << "once, though a touch arrives twice";
            touch(header, header.sideTimeLabel().getBounds().getCentre());
            EXPECT_EQ(taps, 2);
            EXPECT_EQ(selects, 0);
            touch(header, header.titleLabel().getBounds().getCentre());
            EXPECT_EQ(taps, 2);
            EXPECT_GT(selects, 0) << "beside it a click still selects";
        }
}

TEST(DeckHeader, TheChosenTimePaintsLargerThanTheOther)
{
    for (const auto titleBar : {true, false})
        for (const auto mode : {decktime::Mode::remain, decktime::Mode::elapsed})
        {
            TitleBar bar(0, {1366, 742});
            auto& header = bar.header;
            header.setTitleBar(titleBar);
            DeckHeader::Shown shown;
            shown.loaded = true;
            shown.seconds = 557.9;
            shown.lengthSeconds = 683.4;
            shown.remainingSeconds = 125.5;
            shown.timeMode = mode;
            header.show(shown);
            header.showLamps(steady);
            const auto remains = mode == decktime::Mode::remain;
            EXPECT_EQ(header.timeText(), remains ? "-2:05.5" : "9:17.9");
            EXPECT_EQ(header.sideTimeText(), remains ? "9:17.9" : "-2:05.5");
            const auto image = header.createComponentSnapshot(header.getLocalBounds(), false, 1.0f);
            const auto large = inkHeight(image, header.timeLabel().getBounds(), palette::text);
            const auto small = inkHeight(image, header.sideTimeLabel().getBounds(), palette::textDim);
            EXPECT_GT(small, 0);
            EXPECT_GT(large * 2, small * 3) << large << " to " << small;
        }
}

// The remaining time carries the warning, large or small.
TEST(DeckHeader, TheRemainingTimePaintsOrangeAndBlinksByThePhaseGiven)
{
    using decktime::Warning;
    for (const auto mode : {decktime::Mode::remain, decktime::Mode::elapsed})
    {
        TitleBar bar(1, {1366, 742}); // deck B: nothing else is orange
        auto& header = bar.header;
        DeckHeader::Shown shown;
        shown.loaded = true;
        shown.seconds = 557.9;
        shown.lengthSeconds = 683.4;
        shown.remainingSeconds = 9.5;
        shown.timeMode = mode;
        const auto& label = mode == decktime::Mode::remain ? header.timeLabel() : header.sideTimeLabel();
        // How orange the strongest pixel is: small letters are all edge, none of their pixels has the full colour.
        const auto orange = [&](DeckLamps lamps) {
            header.show(shown);
            header.showLamps(lamps);
            juce::Image image(juce::Image::RGB, header.getWidth(), header.getHeight(), true);
            juce::Graphics g(image);
            g.fillAll(palette::panel); // the window's tile: a dimmed colour shows only over its ground
            header.paintEntireComponent(g, false);
            int most = 0;
            for (int y = label.getY(); y < label.getBottom(); ++y)
                for (int x = label.getX(); x < label.getRight(); ++x)
                    most = std::max(most, image.getPixelAt(x, y).getRed() - image.getPixelAt(x, y).getBlue());
            return most;
        };
        const auto lit = orange(ending(Warning::orange, true));
        EXPECT_LT(orange(ending(Warning::none, true)), 10);
        EXPECT_GT(lit, 100);
        EXPECT_EQ(orange(ending(Warning::orange, false)), lit) << "this stage does not blink";
        EXPECT_EQ(orange(ending(Warning::blink, true)), lit);
        EXPECT_LT(orange(ending(Warning::blink, false)), lit / 2) << "the dark half";
    }
}

// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "ui/DeckTempoRow.h"
#include "ui/DeskLook.h"
#include "ui/DualView.h"
#include "ui/Palette.h"
#include "ui/TunesLook.h"
#include "UiTestImages.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <functional>
#include <utility>
#include <vector>

namespace
{
struct TempoRow : ::testing::Test
{
    DeckTempoRow row{0};
    std::vector<double> tempi;
    std::vector<bool> keyLocks;
    std::vector<tempo::Range> ranges;

    TempoRow()
    {
        row.onTempo = [this](double ratio) { tempi.push_back(ratio); };
        row.onKeyLock = [this](bool on) { keyLocks.push_back(on); };
        row.onRange = [this](tempo::Range r) { ranges.push_back(r); };
        row.setSize(640, 57);
    }

    // LookAndFeel_V2::drawButtonText's indents either side of the text (as ShotKeysTest checks them).
    static int roomFor(juce::TextButton& key)
    {
        const auto font = key.getLookAndFeel().getTextButtonFont(key, key.getHeight());
        const auto indent = std::min(juce::roundToInt(font.getHeight() * 0.6f), 2 + std::min(key.getWidth(), key.getHeight()) / 4);
        return key.getWidth() - 2 * indent - juce::GlyphArrangement::getStringWidthInt(font, key.getButtonText());
    }
};
} // namespace

// 0 % is the pot's middle: its arc shows only how far the tempo is off.
TEST_F(TempoRow, TheTempoPotIsBipolar)
{
    EXPECT_TRUE((bool)row.fader().getProperties()[desk::bipolar]);
}

// One line (mockup play-mirrored, 2026-12-09), from the mixer outwards: PLAY, CUE, SYNC, MASTER, KEY, the
// range, the pitch pot and the readout. Deck A's mixer is at its right, so A reads right to left; deck B is
// A mirrored. Nothing overlaps, everything in the row, every key keeps its word; RESET is gone (a double
// click on the pot returns it to 0 %).
TEST_F(TempoRow, OneLineFromTheMixerOutwards)
{
    for (const auto width : {470, 640, 940})
    {
        for (const auto mirrored : {false, true})
        {
            row.setMirrored(mirrored);
            row.setSize(width, 57);
            const auto where = juce::String(width) + (mirrored ? " B" : " A");
            std::vector<juce::Rectangle<int>> inward{row.readoutArea(),          row.fader().getBounds(),
                                                     row.rangeKey().getBounds(),  row.keyLockKey().getBounds(),
                                                     row.masterKey().getBounds(), row.syncKey().getBounds(),
                                                     row.cueKey().getBounds(),    row.playKey().getBounds()};
            if (mirrored)
                std::reverse(inward.begin(), inward.end());
            for (size_t i = 0; i < inward.size(); ++i)
            {
                EXPECT_FALSE(inward[i].isEmpty()) << i << ", " << where;
                EXPECT_TRUE(row.getLocalBounds().contains(inward[i])) << i << ", " << where;
                EXPECT_NEAR(inward[i].getCentreY(), row.getHeight() / 2, 1) << "one line, " << i << ", " << where;
                if (i > 0)
                    EXPECT_LE(inward[i - 1].getRight(), inward[i].getX()) << i << ", " << where;
            }
            EXPECT_EQ(row.fader().getWidth(), row.fader().getHeight()) << "a pot, " << where;
            EXPECT_FALSE(row.resetKey().isVisible());
            for (auto* key : {&row.playKey(), &row.cueKey(), &row.syncKey(), &row.masterKey(), &row.keyLockKey(),
                              &row.rangeKey()})
                EXPECT_GE(roomFor(*key), 0) << key->getButtonText() << ", " << where;
        }
    }
}

// PLAY's two tiles (mockup play-tiles, 2026-12-12), each two key columns and four rows of the one key size, the
// gap between and around them. PLAY: SYNC MASTER / CUE / PLAY / LOAD. PITCH: the pot alone, centred / the range and
// KEY / LOOP / IN OUT, one tile with one gap all through; the readout is the deck's title's. Deck A: PITCH at the left, PLAY at the right (next to the mixer); deck B the mirror image.
TEST_F(TempoRow, InTilesPitchAndPlayStandInTwoTilesOfFourRows)
{
    constexpr int keyW = 68, keyH = 38, gap = 6;
    constexpr int tileW = 2 * keyW + 3 * gap, tileH = 4 * keyH + 5 * gap;
    for (const auto mirrored : {false, true})
    {
        row.setMirrored(mirrored);
        row.setSize(2 * tileW + gap, tileH);
        row.setTileGrid(keyW, keyH, gap);
        const auto pitchX = mirrored ? tileW + gap : 0, playX = mirrored ? 0 : tileW + gap;
        const auto cell = [&](int tileX, int column, int r) {
            return juce::Rectangle<int>(tileX + gap + column * (keyW + gap), gap + r * (keyH + gap), keyW, keyH);
        };
        const auto where = mirrored ? "B" : "A";
        EXPECT_EQ(row.syncKey().getBounds(), cell(playX, 0, 0)) << where;
        EXPECT_EQ(row.masterKey().getBounds(), cell(playX, 1, 0)) << where;
        EXPECT_EQ(row.cueKey().getBounds(), cell(playX, 0, 1).getUnion(cell(playX, 1, 1))) << where;
        EXPECT_EQ(row.playKey().getBounds(), cell(playX, 0, 2).getUnion(cell(playX, 1, 2))) << where;
        EXPECT_EQ(row.loadKey().getBounds(), cell(playX, 0, 3).getUnion(cell(playX, 1, 3))) << where;
        const auto potCell = cell(pitchX, 0, 0).getUnion(cell(pitchX, 1, 0));
        EXPECT_TRUE(potCell.contains(row.fader().getBounds())) << where;
        EXPECT_EQ(row.fader().getWidth(), row.fader().getHeight()) << "a pot, " << where;
        EXPECT_EQ(row.fader().getHeight(), keyH) << "one key row high, " << where;
        EXPECT_NEAR(row.fader().getBounds().getCentreX(), potCell.getCentreX(), 1) << "in the middle, " << where;
        // The bend keys take what the pot leaves of its row, − at the left on both decks.
        const auto minus = row.slowerKey().getBounds(), plus = row.fasterKey().getBounds();
        EXPECT_EQ(minus.getTopLeft(), potCell.getTopLeft()) << where;
        EXPECT_EQ(plus.getBottomRight(), potCell.getBottomRight()) << where;
        EXPECT_EQ(minus.getHeight(), keyH) << where;
        EXPECT_EQ(row.fader().getX() - minus.getRight(), gap) << "the one gap, " << where;
        EXPECT_NEAR(plus.getX() - row.fader().getRight(), gap, 1) << where;
        EXPECT_NEAR(minus.getWidth(), plus.getWidth(), 1) << where;
        EXPECT_TRUE(row.readoutArea().isEmpty()) << "the title has it, " << where;
        EXPECT_EQ(row.rangeKey().getBounds(), cell(pitchX, 0, 1)) << where;
        EXPECT_EQ(row.keyLockKey().getBounds(), cell(pitchX, 1, 1)) << where;
        EXPECT_EQ(row.loopKey().getBounds(), cell(pitchX, 0, 2)) << where;
        EXPECT_EQ(row.loopSizeKey().getBounds(), cell(pitchX, 1, 2)) << "the beat loop's size beside LOOP, " << where;
        EXPECT_EQ(row.loopInKey().getBounds(), cell(pitchX, 0, 3)) << where;
        EXPECT_EQ(row.loopOutKey().getBounds(), cell(pitchX, 1, 3)) << where;
        for (auto* key : {&row.loopKey(), &row.loopSizeKey(), &row.loopInKey(), &row.loopOutKey()})
            EXPECT_TRUE(key->isVisible()) << key->getButtonText();
        EXPECT_TRUE(row.loadKey().isVisible());
        EXPECT_FALSE(row.resetKey().isVisible());
    }
}

// At the real deck columns (dualview::layoutFor at the 1366x768 and 1920x1080 pages, MainWindow's line): every
// key the layout's key size, every word fits its key, nothing overlapping.
TEST_F(TempoRow, AtTheRealColumnsTheKeysAreTheLayoutsAndHoldTheirWords)
{
    const auto line = juce::roundToInt(juce::FontOptions().getHeight() * 1.7f);
    for (const auto page : {juce::Rectangle<int>{0, 0, 1366, 742}, juce::Rectangle<int>{0, 0, 1920, 1054}})
    {
        const auto layout = dualview::layoutFor(page, line);
        for (int d = 0; d < dualview::decks; ++d)
        {
            const auto where = juce::String(page.getWidth()) + " deck " + juce::String(d);
            const auto& deck = layout.deck[d];
            const auto tiles = deck.playTile.getUnion(deck.pitchTile);
            row.setMirrored(d == 1);
            row.setSize(tiles.getWidth(), tiles.getHeight());
            row.setTileGrid(layout.keyWidth, layout.keyHeight, layout.gap);
            std::vector<juce::Rectangle<int>> parts{row.fader().getBounds()};
            for (auto* key : {&row.playKey(), &row.cueKey(), &row.syncKey(), &row.masterKey(), &row.keyLockKey(),
                              &row.rangeKey(), &row.loadKey(), &row.loopKey(), &row.loopInKey(), &row.loopOutKey()})
            {
                parts.push_back(key->getBounds());
                EXPECT_EQ(key->getHeight(), layout.keyHeight) << key->getButtonText() << ", " << where;
                EXPECT_GE(roomFor(*key), 0) << key->getButtonText() << ", " << where;
            }
            row.showLoop({true, true, false, true, true, true, 16, false}); // the words SHIFT brings
            for (auto* key : {&row.loopKey(), &row.loopInKey(), &row.loopOutKey()})
                EXPECT_GE(roomFor(*key), 0) << key->getButtonText() << ", " << where;
            row.showLoop({});
            for (auto* key : {&row.slowerKey(), &row.fasterKey(), &row.loopSizeKey()}) // the sign is large and may use the whole width
            {
                parts.push_back(key->getBounds());
                const auto font = key->getLookAndFeel().getTextButtonFont(*key, key->getHeight());
                EXPECT_EQ(key->getHeight(), layout.keyHeight) << where;
                EXPECT_GE(font.getHeight(), 15.0f) << where;
                EXPECT_LT(juce::GlyphArrangement::getStringWidthInt(font, key->getButtonText()), key->getWidth()) << where;
            }
            for (size_t i = 0; i < parts.size(); ++i)
            {
                EXPECT_TRUE(row.getLocalBounds().contains(parts[i])) << i << ", " << where;
                for (size_t j = i + 1; j < parts.size(); ++j)
                    EXPECT_FALSE(parts[i].intersects(parts[j])) << i << " and " << j << ", " << where;
            }
        }
    }
}

// LOAD: the PLAY tile's last key asks for the library's highlighted track on this deck.
TEST_F(TempoRow, TheLoadKeyAsksForTheHighlightedTrack)
{
    int loads = 0;
    row.onLoad = [&loads] { ++loads; };
    row.loadKey().onClick();
    EXPECT_EQ(loads, 1);
}

// PLAY and CUE: what the deck does is the window's; the row shows PAUSE while it plays and dims both when
// the deck is empty.
TEST_F(TempoRow, PlayAndCueTellTheWindow)
{
    int plays = 0;
    row.onPlay = [&plays] { ++plays; };
    row.showTransport(false, false);
    EXPECT_FALSE(row.playKey().isEnabled());
    EXPECT_FALSE(row.cueKey().isEnabled());
    row.showTransport(true, false);
    EXPECT_EQ(row.playKey().getButtonText(), "PLAY");
    row.playKey().onClick();
    EXPECT_EQ(plays, 1);
    row.showTransport(true, true);
    EXPECT_EQ(row.playKey().getButtonText(), "PAUSE") << "as the header's key was";
}

// CUE acts while it is held, so the window hears its press and its release, each once, whatever ends the press.
TEST_F(TempoRow, CueSendsDownAndUp)
{
    std::vector<bool> edges;
    row.onCue = [&edges](bool down) { edges.push_back(down); };
    row.setVisible(true);
    row.showTransport(true, false);
    auto& cue = row.cueKey();
    using State = juce::Button::ButtonState;
    const auto expectOnePress = [&](const char* endedBy) {
        EXPECT_EQ(edges, (std::vector<bool>{true, false})) << endedBy;
        edges.clear();
        cue.setState(State::buttonNormal);
        row.setVisible(true);
        row.showTransport(true, false);
        edges.clear();
    };
    cue.setState(State::buttonOver);
    EXPECT_TRUE(edges.empty()) << "hovering is no press";
    cue.setState(State::buttonDown);
    cue.setState(State::buttonOver);
    expectOnePress("the finger goes up");
    cue.setState(State::buttonDown);
    cue.setState(State::buttonNormal);
    expectOnePress("the finger leaves the key");
    cue.setState(State::buttonDown);
    row.showTransport(false, false);
    expectOnePress("the key is disabled");
    cue.setState(State::buttonDown);
    row.setVisible(false);
    expectOnePress("the page changes");
    cue.setState(State::buttonDown);
    row.showLamps({cuelight::CueLight::blink, cuelight::CueLight::steady, false});
    EXPECT_EQ(edges, std::vector<bool>{true}) << "its light is not its press";
}

// PLAY green and CUE orange, on both decks: steady, the dark half of the blink (the plain key, its letters in the
// key's colour) and off. Painted, and looked at.
TEST_F(TempoRow, PlayAndCuePaintTheirLamps)
{
    using cuelight::CueLight;
    DeckTempoRow deckB(1);
    for (auto* shownRow : {&row, &deckB})
    {
        auto& r = *shownRow;
        const auto where = shownRow == &row ? "A" : "B";
        r.setSize(300, 180);
        r.setTileGrid(68, 38, 6);
        const auto face = [&](juce::TextButton& key) {
            const auto image = r.createComponentSnapshot(r.getLocalBounds());
            return image.getPixelAt(key.getX() + 8, key.getBounds().getCentreY());
        };
        const auto letters = [&](juce::TextButton& key, juce::Colour colour) {
            const auto image = r.createComponentSnapshot(r.getLocalBounds());
            int count = 0;
            for (int y = key.getY() + 4; y < key.getBottom() - 4; ++y)
                for (int x = key.getX() + 12; x < key.getRight() - 12; ++x)
                {
                    const auto pixel = image.getPixelAt(x, y);
                    count += pixel.getSaturation() > 0.45f && std::abs(pixel.getHue() - colour.getHue()) < 0.04f ? 1 : 0;
                }
            return count;
        };
        const auto isLit = [](juce::Colour pixel, juce::Colour colour) {
            return pixel.getSaturation() > 0.45f && std::abs(pixel.getHue() - colour.getHue()) < 0.04f;
        };
        r.showTransport(true, false);
        r.showLamps({CueLight::steady, CueLight::steady, false});
        EXPECT_TRUE(isLit(face(r.playKey()), palette::play)) << where << ": steady is lit in the dark half too";
        EXPECT_TRUE(isLit(face(r.cueKey()), palette::cue)) << where;
        r.showLamps({CueLight::blink, CueLight::blink, true});
        EXPECT_TRUE(isLit(face(r.playKey()), palette::play)) << where;
        EXPECT_TRUE(isLit(face(r.cueKey()), palette::cue)) << where;
        for (const auto& dark : {DeckLamps{CueLight::blink, CueLight::blink, false}, DeckLamps{CueLight::off, CueLight::off, true}})
        {
            r.showLamps(dark);
            EXPECT_LT(face(r.playKey()).getSaturation(), 0.2f) << where << ": the plain key";
            EXPECT_LT(face(r.cueKey()).getSaturation(), 0.2f) << where;
            EXPECT_GT(letters(r.playKey(), palette::play), 10) << where << ": green letters";
            EXPECT_GT(letters(r.cueKey(), palette::cue), 10) << where << ": orange letters";
        }
    }
}

// The widest range word (±50%) keeps its key's width: cycling never moves the fader's ends.
TEST_F(TempoRow, TheRangeKeyIsAsWideAsItsWidestWord)
{
    const auto faderBounds = row.fader().getBounds();
    for (int i = 0; i < 3; ++i)
    {
        row.rangeKey().triggerClick();
        juce::MessageManager::getInstance()->runDispatchLoopUntil(5);
        EXPECT_GE(roomFor(row.rangeKey()), 0) << row.rangeKey().getButtonText();
        EXPECT_EQ(row.fader().getBounds(), faderBounds);
    }
}

// The fader reports the tempo it gives; RESET and the double click return it to 0 %.
TEST_F(TempoRow, TheFaderPlaysItsTempoAndResetAndTheDoubleClickReturnToZero)
{
    row.fader().setValue(0.5, juce::sendNotificationSync);
    ASSERT_FALSE(tempi.empty());
    EXPECT_DOUBLE_EQ(tempi.back(), 1.04);
    EXPECT_DOUBLE_EQ(row.model().ratio(), 1.04);
    EXPECT_TRUE(row.fader().isDoubleClickReturnEnabled());
    EXPECT_DOUBLE_EQ(row.fader().getDoubleClickReturnValue(), 0.0) << "the double click: 0 %";
    row.resetKey().triggerClick();
    juce::MessageManager::getInstance()->runDispatchLoopUntil(5);
    EXPECT_DOUBLE_EQ(tempi.back(), 1.0);
    EXPECT_DOUBLE_EQ(row.fader().getValue(), 0.0);
}

// The range key cycles ±8 -> ±16 -> ±50 and says so; the tempo playing stays (nothing reported), the
// fader moves to where it is in the new range.
TEST_F(TempoRow, TheRangeKeyCyclesAndKeepsTheTempo)
{
    const auto plusMinus = juce::String::fromUTF8("\xc2\xb1");
    EXPECT_EQ(row.rangeKey().getButtonText(), plusMinus + "8%");
    row.fader().setValue(0.5, juce::sendNotificationSync); // +4 %
    const auto reported = tempi.size();
    row.rangeKey().triggerClick();
    juce::MessageManager::getInstance()->runDispatchLoopUntil(5);
    EXPECT_EQ(row.rangeKey().getButtonText(), plusMinus + "16%");
    ASSERT_EQ(ranges.size(), 1u);
    EXPECT_EQ(ranges.back(), tempo::Range::middle);
    EXPECT_EQ(tempi.size(), reported) << "no new tempo";
    EXPECT_DOUBLE_EQ(row.fader().getValue(), 0.25);
    row.rangeKey().triggerClick();
    row.rangeKey().triggerClick();
    juce::MessageManager::getInstance()->runDispatchLoopUntil(5);
    EXPECT_EQ(row.rangeKey().getButtonText(), plusMinus + "8%");
    row.setRange(tempo::Range::wide);
    EXPECT_EQ(row.rangeKey().getButtonText(), plusMinus + "50%");
    EXPECT_EQ(ranges.size(), 3u) << "setRange is not reported";
}

// KEY (key lock) is on at first (decided 2026-12-09) and reports each press.
TEST_F(TempoRow, KeyIsOnAtFirstAndReportsItsPress)
{
    EXPECT_TRUE(row.keyLocked());
    EXPECT_TRUE(row.keyLockKey().getToggleState());
    row.keyLockKey().triggerClick();
    juce::MessageManager::getInstance()->runDispatchLoopUntil(5);
    ASSERT_EQ(keyLocks.size(), 1u);
    EXPECT_FALSE(keyLocks.back());
    row.setKeyLock(true);
    EXPECT_TRUE(row.keyLocked());
    EXPECT_EQ(keyLocks.size(), 1u) << "setKeyLock is not reported";
}

// The readout: the grid's BPM times the tempo over the percentage; "--" without a grid.
TEST_F(TempoRow, TheReadoutIsTheBpmPlayedAndThePercentage)
{
    row.setGridBpm(128.0);
    EXPECT_EQ(row.bpmReadout(), "128.0 BPM");
    EXPECT_EQ(row.percentReadout(), "0.0%");
    row.fader().setValue(2.5 / 8.0, juce::sendNotificationSync);
    EXPECT_EQ(row.bpmReadout(), "131.2 BPM");
    EXPECT_EQ(row.percentReadout(), "+2.5%");
    row.setGridBpm(std::nullopt);
    EXPECT_EQ(row.bpmReadout(), "-- BPM");
    EXPECT_EQ(row.percentReadout(), "+2.5%") << "the fader still works without a grid";
}

// A new track starts at 0 % and says so.
TEST_F(TempoRow, ANewTrackStartsAtZero)
{
    row.fader().setValue(-0.5, juce::sendNotificationSync);
    row.startTrack();
    EXPECT_DOUBLE_EQ(row.model().ratio(), 1.0);
    EXPECT_DOUBLE_EQ(row.fader().getValue(), 0.0);
    ASSERT_FALSE(tempi.empty());
    EXPECT_DOUBLE_EQ(tempi.back(), 1.0);
}

// SYNC and MASTER dimmed with the reason as their tip, while they cannot be pressed.
TEST_F(TempoRow, SyncAndMasterAreDimmedWithTheirReason)
{
    DeckTempoRow::SyncShown shown;
    shown.syncWhy = "SYNC needs a beat grid on both decks";
    shown.masterWhy = "MASTER: next step";
    row.showSync(shown);
    EXPECT_FALSE(row.syncKey().isEnabled());
    EXPECT_EQ(row.syncKey().getTooltip(), shown.syncWhy);
    EXPECT_FALSE(row.masterKey().isEnabled());
    EXPECT_EQ(row.masterKey().getTooltip(), shown.masterWhy);
    row.showSync({});
    EXPECT_TRUE(row.syncKey().isEnabled());
    EXPECT_TRUE(row.masterKey().isEnabled());
    EXPECT_NE(row.syncKey().getTooltip(), shown.syncWhy);
}

// Synced: SYNC lit, the fader greyed, the readout the tempo followed and whom it follows (in room of its
// own: the line keeps its words at the narrowest row). Released, the fader takes the tempo it plays.
TEST_F(TempoRow, SyncedTheFaderIsGreyedAndTheReadoutFollows)
{
    row.setGridBpm(128.0);
    DeckTempoRow::SyncShown shown;
    shown.synced = true;
    shown.follows = 1;
    shown.playedRatio = 1.025;
    row.showSync(shown);
    EXPECT_TRUE(row.syncKey().getToggleState());
    EXPECT_FALSE(row.fader().isEnabled());
    EXPECT_EQ(row.bpmReadout(), "131.2 BPM");
    EXPECT_EQ(row.percentReadout(), "+2.5% (follows B)");
    row.setSize(470, 88);
    const auto font = row.readoutFont(false);
    EXPECT_GE(row.readoutArea().getWidth(), juce::GlyphArrangement::getStringWidthInt(font, "+50.0% (follows B)"));
    EXPECT_GE(row.readoutArea().getWidth(),
              juce::GlyphArrangement::getStringWidthInt(row.readoutFont(true), "000.0 BPM"));

    const auto reported = tempi.size();
    row.showSync({});
    row.takeRatio(1.025);
    EXPECT_TRUE(row.fader().isEnabled());
    EXPECT_FALSE(row.syncKey().getToggleState());
    EXPECT_DOUBLE_EQ(row.model().ratio(), 1.025);
    EXPECT_NEAR(row.fader().getValue(), 2.5 / 8.0, 1e-9);
    EXPECT_EQ(row.percentReadout(), "+2.5%");
    EXPECT_EQ(tempi.size(), reported) << "it plays that tempo already";
}

// MASTER lit on the master deck.
TEST_F(TempoRow, MasterIsLitOnTheMaster)
{
    DeckTempoRow::SyncShown shown;
    shown.master = true;
    row.showSync(shown);
    EXPECT_TRUE(row.masterKey().getToggleState());
    row.showSync({});
    EXPECT_FALSE(row.masterKey().getToggleState());
}

// Synced but leading (the master, whose SYNC does nothing): the fader is its own, live, at the tempo the deck
// plays; a move is reported.
TEST_F(TempoRow, ASyncedDeckThatLeadsKeepsItsFader)
{
    DeckTempoRow::SyncShown shown;
    shown.synced = true;
    shown.master = true;
    shown.playedRatio = 1.04;
    row.showSync(shown);
    EXPECT_TRUE(row.fader().isEnabled());
    EXPECT_DOUBLE_EQ(row.model().ratio(), 1.04) << "the fader takes the tempo played";
    EXPECT_DOUBLE_EQ(row.fader().getValue(), 0.5);
    row.fader().setValue(0.25, juce::sendNotificationSync);
    ASSERT_FALSE(tempi.empty());
    EXPECT_DOUBLE_EQ(tempi.back(), 1.02);
}

// The loop keys exist on the tiles only; the line (no tiles) has none.
TEST_F(TempoRow, TheLineHasNoLoopOrBendKeys)
{
    for (auto* key : {&row.loopKey(), &row.loopSizeKey(), &row.loopInKey(), &row.loopOutKey(), &row.slowerKey(), &row.fasterKey()})
        EXPECT_FALSE(key->isVisible()) << key->getButtonText();
}

// LOOP, IN and OUT tell the window; LOOP is lit while a loop runs, IN while a start is marked; LOOP is dimmed
// while there is no loop to start or end, and all three while the deck is empty.
TEST_F(TempoRow, TheLoopKeysTellTheWindowAndShowTheLoop)
{
    row.setTileGrid(68, 38, 6);
    int loops = 0, ins = 0, outs = 0;
    row.onLoop = [&] { ++loops; };
    row.onLoopIn = [&] { ++ins; };
    row.onLoopOut = [&] { ++outs; };
    row.showLoop({true, false, false, false});
    row.loopInKey().onClick();
    row.loopOutKey().onClick();
    row.loopKey().onClick();
    EXPECT_EQ(ins, 1);
    EXPECT_EQ(outs, 1);
    EXPECT_EQ(loops, 1);
    EXPECT_FALSE(row.loopKey().isEnabled()) << "nothing to loop yet";
    EXPECT_FALSE(row.loopKey().getToggleState());

    row.showLoop({true, true, false, true});
    EXPECT_TRUE(row.loopKey().isEnabled());
    EXPECT_TRUE(row.loopKey().getToggleState()) << "lit while it runs";
    EXPECT_FALSE(row.loopInKey().getToggleState());
    row.showLoop({true, false, true, true});
    EXPECT_FALSE(row.loopKey().getToggleState());
    EXPECT_TRUE(row.loopInKey().getToggleState()) << "lit while a start is marked";
    row.showLoop({false, false, false, false});
    for (auto* key : {&row.loopKey(), &row.loopInKey(), &row.loopOutKey()})
        EXPECT_FALSE(key->isEnabled()) << "an empty deck: " << key->getButtonText();
}

// The window paints the tiles: between its keys the row is clear, so the raised ground shows.
// The beat loop's size: a tap steps it, 16 back to 1; grey without a grid, lit while the running loop is that long.
TEST_F(TempoRow, TheLoopSizeStepsAndShows)
{
    std::vector<int> chosen;
    row.onLoopSize = [&](int beats) { chosen.push_back(beats); };
    DeckTempoRow::LoopShown shown;
    shown.loaded = true;
    row.showLoop(shown);
    EXPECT_FALSE(row.loopSizeKey().isEnabled()) << "no grid";
    shown.grid = true;
    row.showLoop(shown);
    EXPECT_TRUE(row.loopSizeKey().isEnabled());
    EXPECT_EQ(row.loopSizeKey().getButtonText(), "4");
    EXPECT_FALSE(row.loopSizeKey().getToggleState());
    ASSERT_TRUE(row.loopSizeKey().onClick != nullptr);
    row.loopSizeKey().onClick();
    shown.beats = 16;
    shown.running = shown.hasLoop = shown.sized = true;
    row.showLoop(shown);
    EXPECT_EQ(row.loopSizeKey().getButtonText(), "16");
    EXPECT_TRUE(row.loopSizeKey().getToggleState());
    row.loopSizeKey().onClick();
    EXPECT_EQ(chosen, (std::vector<int>{8, 1}));
}

// SHIFT is the loop keys' second layer: the words change, and a key with nothing to do there is grey.
TEST_F(TempoRow, WithShiftTheLoopKeysAreTheBeatLoopAndHalfAndDouble)
{
    DeckTempoRow::LoopShown shown;
    shown.loaded = shown.grid = shown.shift = true;
    row.showLoop(shown);
    EXPECT_EQ(row.loopKey().getButtonText(), "BEATS");
    EXPECT_EQ(row.loopInKey().getButtonText(), juce::String::fromUTF8("\xc3\xb7") + "2");
    EXPECT_EQ(row.loopOutKey().getButtonText(), juce::String::fromUTF8("\xc3\x97") + "2");
    EXPECT_TRUE(row.loopKey().isEnabled()) << "no loop is needed for a new one";
    EXPECT_FALSE(row.loopInKey().isEnabled()) << "nothing to halve";
    EXPECT_FALSE(row.loopOutKey().isEnabled());
    shown.running = shown.hasLoop = true;
    row.showLoop(shown);
    EXPECT_TRUE(row.loopInKey().isEnabled());
    EXPECT_TRUE(row.loopOutKey().isEnabled());
    shown.grid = false;
    row.showLoop(shown);
    EXPECT_FALSE(row.loopKey().isEnabled()) << "beats need a grid";
    EXPECT_TRUE(row.loopInKey().isEnabled()) << "half of a loop does not";
    shown.shift = false;
    row.showLoop(shown);
    EXPECT_EQ(row.loopKey().getButtonText(), "LOOP");
    EXPECT_EQ(row.loopInKey().getButtonText(), "IN");
    EXPECT_EQ(row.loopOutKey().getButtonText(), "OUT");
    EXPECT_TRUE(row.loopKey().isEnabled());
}

TEST_F(TempoRow, InTilesTheRowHasNoGroundOfItsOwn)
{
    row.setSize(2 * 154 + 6, 182);
    row.setTileGrid(68, 38, 6);
    const auto picture = row.createComponentSnapshot(row.getLocalBounds(), false, 1.0f);
    EXPECT_EQ(picture.getPixelAt(3, 60).getAlpha(), 0) << "PITCH's padding";
    EXPECT_EQ(picture.getPixelAt(77, 60).getAlpha(), 0) << "between two keys";
    EXPECT_GT(picture.getPixelAt(row.playKey().getBounds().getCentreX(), row.playKey().getY() + 4).getAlpha(), 100);
}

// Painted at the real 1366x768 column: the lit LOOP key's face is the deck's colour, the others are not.
TEST_F(TempoRow, TheLitLoopKeyPaintsInTheDecksColour)
{
    const auto line = juce::roundToInt(juce::FontOptions().getHeight() * 1.7f);
    const auto layout = dualview::layoutFor({0, 0, 1366, 742}, line);
    const auto& deck = layout.deck[0];
    const auto tiles = deck.playTile.getUnion(deck.pitchTile);
    row.setSize(tiles.getWidth(), tiles.getHeight());
    row.setTileGrid(layout.keyWidth, layout.keyHeight, layout.gap);
    row.showLoop({true, true, false, true});
    const auto picture = row.createComponentSnapshot(row.getLocalBounds(), false, 1.0f);
    const auto loopFace = row.loopKey().getBounds().reduced(row.loopKey().getHeight() / 4);
    const auto colourAt = [&](juce::Point<int> p) { return picture.getPixelAt(p.x, p.y); };
    const auto lit = colourAt({loopFace.getX() + 1, loopFace.getCentreY()});
    EXPECT_LT(std::abs(lit.getHue() - palette::deckA.getHue()), 0.03f) << lit.toDisplayString(true).toStdString();
    EXPECT_GT(uitest::distinctColours(picture, row.loopKey().getBounds()), 2) << "a key with its word";
    const auto inFace = row.loopInKey().getBounds().reduced(row.loopInKey().getHeight() / 4);
    EXPECT_NE(colourAt({inFace.getX() + 1, inFace.getCentreY()}), lit);
    EXPECT_GT(uitest::pixelsUnlike(picture, row.fader().getBounds(), palette::panel), 0) << "the pot is painted";
}

// Load Lock: LOAD is greyed with a small lock beside its word, and still takes a press, which says why.
TEST_F(TempoRow, ALockedLoadIsGreyWithALockAndStillPresses)
{
    row.setTileGrid(50, 38, 7);
    row.setSize(4 * 50 + 7 * 7, 4 * 38 + 5 * 7);
    auto& load = row.loadKey();
    const auto paint = [&load] { return load.createComponentSnapshot(load.getLocalBounds(), false, 1.0f); };
    const auto brightest = [](const juce::Image& image) {
        float most = 0.0f;
        for (int y = 0; y < image.getHeight(); ++y)
            for (int x = 0; x < image.getWidth(); ++x)
                most = std::max(most, image.getPixelAt(x, y).getBrightness() * image.getPixelAt(x, y).getFloatAlpha());
        return most;
    };
    const auto free = paint();
    DeckLamps lamps;
    lamps.loadLocked = true;
    row.showLamps(lamps);
    const auto locked = paint();
    EXPECT_LT(brightest(locked), brightest(free) * 0.75f) << "greyed";
    load.setEnabled(false);
    load.getProperties().set(TunesLook::locked, false);
    const auto disabled = paint();
    load.setEnabled(true);
    int lockPixels = 0;
    for (int y = 0; y < locked.getHeight(); ++y)
        for (int x = 0; x < locked.getWidth() / 2; ++x)
            lockPixels += locked.getPixelAt(x, y) != disabled.getPixelAt(x, y) ? 1 : 0;
    EXPECT_GT(lockPixels, 20) << "a lock, not only grey";

    row.showLamps(lamps);
    int loads = 0;
    row.onLoad = [&loads] { ++loads; };
    EXPECT_TRUE(load.isEnabled());
    load.onClick();
    EXPECT_EQ(loads, 1);
    row.showLamps({});
    EXPECT_NEAR(brightest(paint()), brightest(free), 0.01f);
}

// ---- The bend keys ----

namespace
{
using Bend = std::pair<pitchbend::Direction, bool>;
constexpr auto slower = pitchbend::Direction::slower, faster = pitchbend::Direction::faster;
} // namespace

// A bend that stays would be worse than none: the release comes whatever ends the press.
TEST_F(TempoRow, BendSendsDownAndUp)
{
    row.setTileGrid(50, 38, 7);
    row.setVisible(true);
    row.showTransport(true, true);
    std::vector<Bend> edges;
    row.onBend = [&edges](pitchbend::Direction direction, bool down) { edges.emplace_back(direction, down); };
    using State = juce::Button::ButtonState;
    DeckTempoRow::SyncShown follows;
    follows.synced = true;
    follows.follows = 1;
    const std::vector<std::pair<const char*, std::function<void(juce::Button&)>>> ends{
        {"the finger goes up", [](juce::Button& key) { key.setState(State::buttonOver); }},
        {"the finger leaves the key", [](juce::Button& key) { key.setState(State::buttonNormal); }},
        {"the track goes", [this](juce::Button&) { row.showTransport(false, false); }},
        {"SYNC greys it under the finger", [&](juce::Button&) { row.showSync(follows); }},
        {"the page changes", [this](juce::Button&) { row.setVisible(false); }}};
    for (const auto direction : {slower, faster})
    {
        auto& key = direction == slower ? row.slowerKey() : row.fasterKey();
        for (const auto& [name, end] : ends)
        {
            edges.clear();
            key.setState(State::buttonOver);
            EXPECT_TRUE(edges.empty()) << "hovering is no press";
            key.setState(State::buttonDown);
            EXPECT_EQ(edges, (std::vector<Bend>{{direction, true}})) << name;
            end(key);
            EXPECT_EQ(edges, (std::vector<Bend>{{direction, true}, {direction, false}})) << name;
            key.setState(State::buttonNormal);
            row.setVisible(true);
            row.showTransport(true, true);
            row.showSync({});
        }
    }
}

// Greyed with the pot, by the one condition; without a track too, as PLAY and CUE. Painted, and seen to be grey.
TEST_F(TempoRow, BendKeysAreGreyWithThePotAndPaint)
{
    row.setSize(4 * 50 + 7 * 7, 4 * 38 + 5 * 7);
    row.setTileGrid(50, 38, 7);
    const auto keys = {&row.slowerKey(), &row.fasterKey()};
    const auto brightest = [](juce::Component& key) {
        const auto image = key.createComponentSnapshot(key.getLocalBounds(), false, 1.0f);
        auto most = 0.0f;
        for (int y = 0; y < image.getHeight(); ++y)
            for (int x = 0; x < image.getWidth(); ++x)
                most = std::max(most, image.getPixelAt(x, y).getBrightness() * image.getPixelAt(x, y).getFloatAlpha());
        return most;
    };
    row.showTransport(false, false);
    for (auto* key : keys)
        EXPECT_FALSE(key->isEnabled()) << "no track";
    row.showTransport(true, false);
    std::vector<float> free;
    for (auto* key : keys)
    {
        ASSERT_TRUE(key->isEnabled());
        free.push_back(brightest(*key));
        EXPECT_GT(free.back(), 0.6f) << "its sign is painted";
    }
    DeckTempoRow::SyncShown shown;
    shown.synced = true;
    row.showSync(shown);
    for (auto* key : keys)
        EXPECT_EQ(key->isEnabled(), row.fader().isEnabled()) << "synced, but it leads";
    EXPECT_TRUE(row.fader().isEnabled());
    shown.follows = 1;
    row.showSync(shown);
    row.showTransport(true, true); // the window's refresh does not bring them back
    size_t i = 0;
    for (auto* key : keys)
    {
        EXPECT_EQ(key->isEnabled(), row.fader().isEnabled());
        EXPECT_FALSE(key->isEnabled());
        EXPECT_LT(brightest(*key), free[i++] * 0.75f);
        EXPECT_TRUE(key->getTooltip().contains("SYNC")) << "it says why";
    }
}

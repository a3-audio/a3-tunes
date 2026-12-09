// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "ui/DeckTempoRow.h"
#include "ui/DualView.h"

#include <gtest/gtest.h>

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
        row.setSize(640, 88);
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

// Two lines (decided 2026-12-09, "the tempo fader must be wider"): on the top line left to right SYNC,
// MASTER, KEY, the range, RESET and the readout at the right end; under them the fader on a line of its own,
// across the row. Nothing overlaps, everything in the row, every key keeps its word, at a deck column of
// 1366x768 (about 470 px) and wider.
TEST_F(TempoRow, TheKeysAndTheReadoutOnTopTheFaderUnderThemAcross)
{
    for (const auto width : {470, 640, 940})
    {
        row.setSize(width, 88);
        const std::vector<juce::Component*> order{&row.syncKey(), &row.masterKey(), &row.keyLockKey(), &row.rangeKey(),
                                                  &row.resetKey()};
        for (size_t i = 0; i < order.size(); ++i)
        {
            EXPECT_TRUE(order[i]->isVisible()) << i << " at " << width;
            EXPECT_TRUE(row.getLocalBounds().contains(order[i]->getBounds())) << i << " at " << width;
            EXPECT_LE(order[i]->getBottom(), row.fader().getY()) << "the keys over the fader, " << i << " at " << width;
            if (i > 0)
                EXPECT_LE(order[i - 1]->getRight(), order[i]->getX()) << i << " at " << width;
        }
        EXPECT_LE(row.resetKey().getRight(), row.readoutArea().getX()) << "the readout at the right end, " << width;
        EXPECT_LE(row.readoutArea().getBottom(), row.fader().getY()) << "the readout over the fader, " << width;
        EXPECT_TRUE(row.getLocalBounds().contains(row.readoutArea())) << width;
        EXPECT_TRUE(row.getLocalBounds().contains(row.fader().getBounds())) << width;
        EXPECT_EQ(row.fader().getX(), row.syncKey().getX()) << "the fader across the row, " << width;
        EXPECT_EQ(row.fader().getRight(), row.readoutArea().getRight()) << "the fader across the row, " << width;
        for (auto* key : {&row.syncKey(), &row.masterKey(), &row.keyLockKey(), &row.rangeKey(), &row.resetKey()})
            EXPECT_GE(roomFor(*key), 0) << key->getButtonText() << " at " << width;
    }
}

// The fader at the real deck columns (dualview::layoutFor at the pages under the bars of the 1366x768 and
// 1920x1080 windows, MainWindow's line: the default font's height times 1.7): at least 40 % of the column.
// Why 40 %: at 1366 that is about 190 px for +-8 %, 0.08 % a pixel, against 0.2 % at the 80 px before; a
// CDJ's 6 % range over its ~10 cm fader is about the same per millimetre. Nothing overlaps; the keys keep
// their full letters (no row so narrow that they shrink) and at least the height they had on the single
// line (its 2 lines less the gaps: about 1.7 lines); the fader at least a line tall, to be taken by a finger.
TEST_F(TempoRow, AtTheRealColumnsTheFaderIsAtLeast40PercentAndNothingOverlaps)
{
    const auto line = juce::roundToInt(juce::FontOptions().getHeight() * 1.7f);
    for (const auto page : {juce::Rectangle<int>{0, 0, 1366, 742}, juce::Rectangle<int>{0, 0, 1920, 1054}})
    {
        const auto layout = dualview::layoutFor(page, line);
        for (int d = 0; d < dualview::decks; ++d)
        {
            const auto where = juce::String(page.getWidth()) + " deck " + juce::String(d);
            row.setSize(layout.deck[d].tempo.getWidth(), layout.deck[d].tempo.getHeight());
            EXPECT_GE(row.fader().getWidth(), 0.4 * layout.deck[d].column.getWidth()) << where;
            // Interim (step 1 of the mirrored PLAY page): the row is 2.2 lines; step 4 lays it on one line.
            EXPECT_GE(row.fader().getHeight(), line * 4 / 5) << where;

            std::vector<juce::Rectangle<int>> parts{row.fader().getBounds(), row.readoutArea()};
            for (auto* key : {&row.syncKey(), &row.masterKey(), &row.keyLockKey(), &row.rangeKey(), &row.resetKey()})
            {
                parts.push_back(key->getBounds());
                EXPECT_GE(roomFor(*key), 0) << key->getButtonText() << ", " << where;
                EXPECT_GE(key->getHeight(), line) << key->getButtonText() << ", " << where;
                juce::LookAndFeel_V4 plain;
                EXPECT_FLOAT_EQ(key->getLookAndFeel().getTextButtonFont(*key, key->getHeight()).getHeight(),
                                plain.getTextButtonFont(*key, key->getHeight()).getHeight())
                    << "full letters, " << key->getButtonText() << ", " << where;
            }
            for (size_t i = 0; i < parts.size(); ++i)
            {
                EXPECT_TRUE(row.getLocalBounds().contains(parts[i])) << i << ", " << where;
                for (size_t j = i + 1; j < parts.size(); ++j)
                    EXPECT_FALSE(parts[i].intersects(parts[j])) << i << " and " << j << ", " << where;
            }
            for (const auto* text : {"+50.0% (follows A)", "+50.0% (follows B)"})
                EXPECT_GE(row.readoutArea().getWidth(), juce::GlyphArrangement::getStringWidthInt(row.readoutFont(false), text))
                    << "one line, " << where;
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

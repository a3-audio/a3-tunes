// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "ui/DeckTempoRow.h"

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
        row.setSize(640, 44);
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

// The mockup's order left to right: SYNC, MASTER, KEY, the range, the fader, RESET, the readout; nothing
// overlaps, everything in the row, every key keeps its word, at a deck column of 1366x768 (about 470 px)
// and wider; the fader keeps a fair share of the row.
TEST_F(TempoRow, TheRowHoldsItsPartsInTheMockupsOrderAndEveryWordFits)
{
    for (const auto width : {470, 640, 940})
    {
        row.setSize(width, 44);
        const std::vector<juce::Component*> order{&row.syncKey(), &row.masterKey(), &row.keyLockKey(), &row.rangeKey(),
                                                  &row.fader(), &row.resetKey()};
        for (size_t i = 0; i < order.size(); ++i)
        {
            EXPECT_TRUE(order[i]->isVisible()) << i << " at " << width;
            EXPECT_TRUE(row.getLocalBounds().contains(order[i]->getBounds())) << i << " at " << width;
            if (i > 0)
                EXPECT_LE(order[i - 1]->getRight(), order[i]->getX()) << i << " at " << width;
        }
        EXPECT_LE(row.resetKey().getRight(), row.readoutArea().getX()) << "the readout at the right end, " << width;
        EXPECT_TRUE(row.getLocalBounds().contains(row.readoutArea())) << width;
        for (auto* key : {&row.syncKey(), &row.masterKey(), &row.keyLockKey(), &row.rangeKey(), &row.resetKey()})
            EXPECT_GE(roomFor(*key), 0) << key->getButtonText() << " at " << width;
        EXPECT_GE(row.fader().getWidth(), width / 6) << "the fader keeps room to be moved, " << width;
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
    row.setSize(470, 44);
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

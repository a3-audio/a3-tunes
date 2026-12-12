// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
// The GRID page's model: one constant-tempo grid (a3t analysis.grid) edited by hand, with undo and redo.
#include "ui/BeatGridEdit.h"

#include <gtest/gtest.h>

namespace
{
a3t::Grid gridAt(double bpm, double firstBeat)
{
    a3t::Grid grid;
    grid.bpm = bpm;
    grid.firstBeat = firstBeat;
    grid.method = juce::String("unknown");
    return grid;
}

// 120 BPM: a beat is half a second, a bar two seconds.
BeatGridEdit analysed()
{
    return BeatGridEdit(gridAt(120.0, 0.5), 120.0);
}
} // namespace

TEST(BeatGridEdit, StartsAsLoadedAndClean)
{
    const auto edit = analysed();
    ASSERT_TRUE(edit.grid().has_value());
    EXPECT_DOUBLE_EQ(edit.grid()->bpm, 120.0);
    EXPECT_DOUBLE_EQ(edit.grid()->firstBeat, 0.5);
    EXPECT_FALSE(edit.grid()->corrected);
    EXPECT_FALSE(edit.dirty());
    EXPECT_FALSE(edit.canUndo());
    EXPECT_FALSE(edit.canRedo());
}

// "corrected" = set by hand; analysis never overwrites it (format spec 5.2). The method says how it was found.
TEST(BeatGridEdit, AnEditMarksTheGridCorrectedAndManual)
{
    auto edit = analysed();
    ASSERT_TRUE(edit.nudgeBpm(1));
    EXPECT_NEAR(edit.grid()->bpm, 120.01, 1e-9);
    EXPECT_NEAR(*edit.bpm(), 120.01, 1e-9) << "analysis.bpm follows the grid";
    EXPECT_TRUE(edit.grid()->corrected);
    EXPECT_EQ(edit.grid()->method.value_or({}), "manual");
    EXPECT_TRUE(edit.dirty());
}

TEST(BeatGridEdit, BpmStepsDoubleAndHalve)
{
    auto edit = analysed();
    edit.nudgeBpm(-1);
    EXPECT_NEAR(edit.grid()->bpm, 119.99, 1e-9);
    edit.setBpm(128.0);
    edit.scaleBpm(2.0);
    EXPECT_DOUBLE_EQ(edit.grid()->bpm, 256.0);
    edit.scaleBpm(0.5);
    edit.scaleBpm(0.5);
    EXPECT_DOUBLE_EQ(edit.grid()->bpm, 64.0);
    EXPECT_DOUBLE_EQ(edit.grid()->firstBeat, 0.5) << "a tempo change keeps bar one where it is";
}

TEST(BeatGridEdit, RefusesATempoOutsideItsRange)
{
    auto edit = analysed();
    EXPECT_FALSE(edit.setBpm(0.0));
    EXPECT_FALSE(edit.setBpm(beatgrid::maxBpm + 1.0));
    EXPECT_FALSE(edit.setBpm(std::numeric_limits<double>::quiet_NaN()));
    edit.setBpm(beatgrid::minBpm);
    EXPECT_FALSE(edit.scaleBpm(0.5));
    EXPECT_DOUBLE_EQ(edit.grid()->bpm, beatgrid::minBpm);
    EXPECT_FALSE(edit.why().isEmpty());
}

TEST(BeatGridEdit, ShiftsByBeatsAndMilliseconds)
{
    auto edit = analysed();
    edit.shiftBeats(1);
    EXPECT_DOUBLE_EQ(edit.grid()->firstBeat, 1.0);
    edit.shiftBeats(-2);
    EXPECT_DOUBLE_EQ(edit.grid()->firstBeat, 0.0);
    edit.shiftSeconds(-beatgrid::nudgeSeconds);
    EXPECT_NEAR(edit.grid()->firstBeat, -0.01, 1e-12);
}

// The bar one at the playhead, the grid's numbering kept as near to the old one as it can be: the lines move
// by less than a bar, so events (stored in beats) stay in their bars.
TEST(BeatGridEdit, SetsBarOneAtThePlayheadNearestTheOldOne)
{
    auto edit = analysed();
    ASSERT_TRUE(edit.setBarOneAt(60.75));
    // 60.75 - 30 bars of 2 s = 0.75: the nearest bar phase through the playhead to 0.5.
    EXPECT_NEAR(edit.grid()->firstBeat, 0.75, 1e-9);
    edit.shiftBars(1);
    EXPECT_NEAR(edit.grid()->firstBeat, 2.75, 1e-9);
    edit.shiftBars(-1);
    EXPECT_NEAR(edit.grid()->firstBeat, 0.75, 1e-9);
}

TEST(BeatGridEdit, UndoAndRedoStepThroughTheEdits)
{
    auto edit = analysed();
    edit.shiftBeats(1);
    edit.nudgeBpm(1);
    ASSERT_TRUE(edit.undo());
    EXPECT_DOUBLE_EQ(edit.grid()->bpm, 120.0);
    EXPECT_DOUBLE_EQ(edit.grid()->firstBeat, 1.0);
    ASSERT_TRUE(edit.undo());
    EXPECT_FALSE(edit.dirty()) << "undone to the file's grid: nothing to save";
    EXPECT_FALSE(edit.undo());
    ASSERT_TRUE(edit.redo());
    EXPECT_DOUBLE_EQ(edit.grid()->firstBeat, 1.0);
    edit.shiftBeats(1);
    EXPECT_FALSE(edit.canRedo()) << "a new edit drops what could be redone";
}

TEST(BeatGridEdit, TapsOfOneSeriesAreOneUndoStep)
{
    auto edit = analysed();
    edit.tapBpm(124.0);
    edit.tapBpm(125.0);
    edit.tapBpm(126.0);
    EXPECT_DOUBLE_EQ(edit.grid()->bpm, 126.0);
    edit.undo();
    EXPECT_DOUBLE_EQ(edit.grid()->bpm, 120.0);
    edit.redo();
    edit.shiftBeats(1);
    edit.tapBpm(130.0);
    edit.undo();
    EXPECT_DOUBLE_EQ(edit.grid()->bpm, 126.0) << "a tap after another edit starts a new step";
}

TEST(BeatGridEdit, WithoutAGridOnlyATempoMakesOne)
{
    BeatGridEdit edit({}, std::nullopt);
    EXPECT_FALSE(edit.shiftBeats(1));
    EXPECT_FALSE(edit.setBarOneAt(3.0));
    EXPECT_FALSE(edit.why().isEmpty());
    ASSERT_TRUE(edit.setBpm(128.0));
    ASSERT_TRUE(edit.grid().has_value());
    EXPECT_DOUBLE_EQ(edit.grid()->firstBeat, 0.0);
    EXPECT_EQ(edit.grid()->beatsPerBar, 4);
    EXPECT_TRUE(edit.grid()->corrected);
    EXPECT_TRUE(edit.setBarOneAt(3.0));
}

TEST(BeatGridEdit, RevertAndMarkSaved)
{
    auto edit = analysed();
    edit.shiftBeats(1);
    edit.markSaved();
    EXPECT_FALSE(edit.dirty());
    edit.shiftBeats(1);
    edit.revert();
    EXPECT_DOUBLE_EQ(edit.grid()->firstBeat, 1.0) << "back to the saved grid";
    EXPECT_FALSE(edit.dirty());
}

TEST(BeatGridEdit, WritesItsGridAndTempoIntoTheAnalysis)
{
    auto edit = analysed();
    edit.shiftBeats(1);
    a3t::Analysis analysis;
    analysis.bpm = 99.0;
    analysis.key = a3t::Key{"8A", "Am", 0.5, {}};
    edit.applyTo(analysis);
    ASSERT_TRUE(analysis.grid.has_value());
    EXPECT_DOUBLE_EQ(analysis.grid->firstBeat, 1.0);
    EXPECT_TRUE(analysis.grid->corrected);
    EXPECT_DOUBLE_EQ(*analysis.bpm, 120.0);
    EXPECT_EQ(analysis.key->camelot, "8A") << "nothing else of the analysis changes";
}

// The zoomed view's lines: every beat between two times, the bar ones marked and numbered from 1.
TEST(BeatGridEdit, LinesNumberTheBarsFromOne)
{
    const auto edit = analysed();
    std::vector<beatgrid::Line> lines;
    edit.linesBetween(0.1, 2.6, lines);
    ASSERT_EQ(lines.size(), 5u); // 0.5 1.0 1.5 2.0 2.5
    EXPECT_DOUBLE_EQ(lines[0].seconds, 0.5);
    EXPECT_TRUE(lines[0].bar);
    EXPECT_EQ(lines[0].barNumber, 1);
    EXPECT_FALSE(lines[1].bar);
    EXPECT_TRUE(lines[4].bar);
    EXPECT_EQ(lines[4].barNumber, 2);
    edit.linesBetween(-0.9, 0.1, lines);
    ASSERT_EQ(lines.size(), 2u) << "lines before bar one are kept (beat -2 at -0.5, -1 at 0.0)";
    EXPECT_EQ(lines[1].barNumber, 0);
    EXPECT_FALSE(lines[1].bar);
}

TEST(TapTempo, AveragesTheIntervalsOfOneSeries)
{
    TapTempo tap;
    EXPECT_FALSE(tap.tap(10.0).has_value()) << "one tap is no tempo";
    EXPECT_NEAR(*tap.tap(10.5), 120.0, 1e-9);
    EXPECT_NEAR(*tap.tap(11.0), 120.0, 1e-9);
    EXPECT_NEAR(*tap.tap(11.6), 60.0 / (1.6 / 3.0), 1e-9);
    EXPECT_FALSE(tap.tap(11.6 + beatgrid::tapResetSeconds + 0.1).has_value()) << "a pause starts a new series";
}

TEST(TapTempo, KeepsOnlyTheLastTaps)
{
    TapTempo tap;
    double t = 0.0;
    for (int i = 0; i < 20; ++i, t += 1.0)
        tap.tap(t); // 60 BPM
    for (int i = 0; i < beatgrid::tapsKept; ++i, t += 0.5)
        tap.tap(t);
    EXPECT_NEAR(*tap.tap(t), 120.0, 1e-9) << "the old, slower taps are out of the average";
}

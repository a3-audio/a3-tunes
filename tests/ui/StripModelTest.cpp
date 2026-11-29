// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "ui/StripModel.h"

#include <gtest/gtest.h>

namespace
{
a3t::A3tData withGrid(double bpm, double firstBeat)
{
    a3t::A3tData data;
    a3t::Grid grid;
    grid.bpm = bpm;
    grid.firstBeat = firstBeat;
    data.analysis.grid = grid;
    return data;
}

a3t::Event shot(int stem, double beat)
{
    a3t::Event e;
    e.stem = stem;
    e.beat = beat;
    return e;
}
} // namespace

TEST(StripModel, RowsForStemsAreOneToN)
{
    EXPECT_EQ(rowsFor(StripMode::stems, 3), (std::vector<int>{1, 2}));
    EXPECT_EQ(rowsFor(StripMode::stems, 7), (std::vector<int>{1, 2, 3, 4, 5, 6}));
    EXPECT_TRUE(rowsFor(StripMode::stems, 1).empty());
}

TEST(StripModel, RowsForOriginalIsZero)
{
    EXPECT_EQ(rowsFor(StripMode::original, 5), (std::vector<int>{0}));
    EXPECT_TRUE(rowsFor(StripMode::original, 0).empty());
    EXPECT_TRUE(rowsFor(StripMode::stems, 0).empty());
}

TEST(StripModel, RowsForFiveTracksIsFour)
{
    EXPECT_EQ(rowsFor(StripMode::stems, 5), (std::vector<int>{1, 2, 3, 4}));
}

TEST(StripModel, BeatToSecondsCountsFromTheFirstBeat)
{
    const auto seconds = beatToSeconds(withGrid(120.0, 0.5), 4.0);
    ASSERT_TRUE(seconds.has_value());
    EXPECT_DOUBLE_EQ(*seconds, 2.5);
}

TEST(StripModel, NoGridGivesNoTime)
{
    EXPECT_FALSE(beatToSeconds(a3t::A3tData{}, 4.0).has_value());
    EXPECT_FALSE(beatToSeconds(withGrid(0.0, 0.5), 4.0).has_value());
    EXPECT_FALSE(beatToSeconds(withGrid(std::nan(""), 0.5), 4.0).has_value());
    EXPECT_FALSE(beatToSeconds(withGrid(120.0, 0.5), std::nan("")).has_value());
}

TEST(StripModel, EventAtPicksTheNearestWithinTolerance)
{
    const auto data = withGrid(120.0, 0.0); // a beat is 0.5 s
    const std::vector<a3t::Event> events{shot(0, 1.0), shot(0, 2.0), shot(0, 3.0)};
    EXPECT_EQ(eventAt(events, data, 0, 1.05, 0.1), 1);
    EXPECT_EQ(eventAt(events, data, 0, 0.98, 0.1), 1);
    EXPECT_EQ(eventAt(events, data, 0, 1.3, 0.1), -1);
    EXPECT_EQ(eventAt(events, data, 0, 1.24, 0.3), 1) << "1.0 s (index 1) is nearer than 1.5 s";
    EXPECT_EQ(eventAt(events, a3t::A3tData{}, 0, 1.0, 0.1), -1) << "no grid, no markers";
}

TEST(StripModel, EventAtIgnoresOtherStems)
{
    const auto data = withGrid(120.0, 0.0);
    const std::vector<a3t::Event> events{shot(1, 2.0), shot(0, 4.0)};
    EXPECT_EQ(eventAt(events, data, 0, 1.0, 0.2), -1);
    EXPECT_EQ(eventAt(events, data, 1, 1.0, 0.2), 0);
    EXPECT_EQ(eventAt(events, data, 0, 2.0, 0.2), 1);
}

TEST(StripModel, PeakRangeSpansTheColumnsOfOneTrack)
{
    a3t::Waveform w;
    w.tracks = 2;
    w.columnsPerSecond = 10;
    // track 0: columns (-1,1) (-5,5) (-2,2); track 1: (-10,10) (-20,20) (-30,30)
    w.peaks = {-1, 1, -5, 5, -2, 2, -10, 10, -20, 20, -30, 30};
    EXPECT_EQ(peakRange(w, 0, 0, 2), (std::pair<int, int>{-5, 5}));
    EXPECT_EQ(peakRange(w, 1, 1, 3), (std::pair<int, int>{-30, 30}));
    EXPECT_EQ(peakRange(w, 1, 2, 10), (std::pair<int, int>{-30, 30})) << "cut at the end";
    EXPECT_EQ(peakRange(w, 0, -4, -1), (std::pair<int, int>{0, 0})) << "before the start";
    EXPECT_EQ(peakRange(w, 2, 0, 1), (std::pair<int, int>{0, 0})) << "no such track";
}

TEST(StripModel, ZoomStaysWithinItsSpan)
{
    EXPECT_LT(zoomedSpan(16.0, 1.0f), 16.0);
    EXPECT_GT(zoomedSpan(16.0, -1.0f), 16.0);
    EXPECT_DOUBLE_EQ(zoomedSpan(minStripSpanSeconds, 5.0f), minStripSpanSeconds);
    EXPECT_DOUBLE_EQ(zoomedSpan(maxStripSpanSeconds, -5.0f), maxStripSpanSeconds);
}

TEST(StripModel, SecondsToBeatInvertsBeatToSeconds)
{
    const auto data = withGrid(120.0, 0.5);
    EXPECT_DOUBLE_EQ(*secondsToBeat(data, 0.5), 0.0);
    EXPECT_DOUBLE_EQ(*secondsToBeat(data, 2.5), 4.0);
    EXPECT_DOUBLE_EQ(*secondsToBeat(data, *beatToSeconds(data, 13.25)), 13.25);
    EXPECT_FALSE(secondsToBeat(a3t::A3tData{}, 1.0).has_value());
}

TEST(StripModel, BarBeatTextCountsFromOne)
{
    const auto data = withGrid(120.0, 0.5); // a beat every 0.5 s, four to the bar
    EXPECT_EQ(barBeatText(data, 0.5), "1.1");
    EXPECT_EQ(barBeatText(data, 1.0), "1.2");
    EXPECT_EQ(barBeatText(data, 2.5), "2.1");
    EXPECT_EQ(barBeatText(data, 2.99), "2.1");
    EXPECT_EQ(barBeatText(data, 0.25), "0.4") << "before the first beat";
    EXPECT_EQ(barBeatText(a3t::A3tData{}, 1.0), "-");
}

TEST(StripModel, ClockTextIsMinutesSecondsMilliseconds)
{
    EXPECT_EQ(clockText(0.0), "0:00.000");
    EXPECT_EQ(clockText(83.4567), "1:23.457");
    EXPECT_EQ(clockText(3599.9996), "60:00.000");
    EXPECT_EQ(clockText(-1.0), "0:00.000");
}

// Stems have no fixed function: a row is "Stem N" (the title the writer gives the Matroska track),
// never the a3t.json label a pipeline wrote (low, tops, ...).
TEST(StripModel, RowNamesAreNeutral)
{
    EXPECT_EQ(rowName(0), "Original");
    EXPECT_EQ(rowName(1), "Stem 1");
    EXPECT_EQ(rowName(4), "Stem 4");
}

// StemDeck's marker glyphs (EventMarkerLayout): the pad letters, an orbit by its direction.
TEST(StripModel, ShotGlyphsAreStemDecks)
{
    a3t::Event e;
    e.type = a3t::EventType::shot;
    e.shape = a3t::Shape::orbit;
    EXPECT_EQ(shotGlyph(e), ">");
    e.reversed = true;
    EXPECT_EQ(shotGlyph(e), "<");
    e.shape = a3t::Shape::ping;
    EXPECT_EQ(shotGlyph(e), "C");
    e.shape = a3t::Shape::rise;
    EXPECT_EQ(shotGlyph(e), "R");
    e.shape = a3t::Shape::scat;
    EXPECT_EQ(shotGlyph(e), "S");
    e.type = a3t::EventType::setpos;
    EXPECT_EQ(shotGlyph(e), "") << "StemDeck draws glyphs for shots only";
}

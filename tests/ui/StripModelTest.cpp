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

std::vector<StripMarker> stripMarkers(const std::vector<a3t::Event>& events, const a3t::A3tData& data, double trackSeconds)
{
    StripMarkerBuilder builder;
    return builder.build(events, data, trackSeconds);
}

a3t::Event of(a3t::EventType type, int stem, double beat)
{
    auto e = shot(stem, beat);
    e.type = type;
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

// Every event kind gets a marker of the shared model (a3-analysis eventmarkers, as StemDeck draws
// them), one per event and in the events' order, so a marker's index is its event's.
TEST(StripModel, OneMarkerPerEventWithItsGlyph)
{
    const auto data = withGrid(120.0, 0.0);
    auto reversed = shot(0, 1.0);
    reversed.reversed = true;
    a3t::Event unknown;
    unknown.type = a3t::EventType::unknown;
    const std::vector<a3t::Event> events{of(a3t::EventType::setpos, 0, 1.0), reversed,
                                         of(a3t::EventType::setwidth, 1, 2.0), of(a3t::EventType::resetpos, 0, 3.0),
                                         of(a3t::EventType::resetwidth, 1, 4.0), unknown};
    const auto markers = stripMarkers(events, data, 60.0);

    ASSERT_EQ(markers.size(), events.size());
    const char* glyphs[] = {"P", "<", "W", "P-", "W-"};
    for (size_t i = 0; i < 5; ++i)
    {
        EXPECT_TRUE(markers[i].shown) << i;
        EXPECT_STREQ(eventmarkers::glyphFor(markers[i].marker.kind), glyphs[i]) << i;
        EXPECT_EQ(markers[i].marker.stem, events[i].stem) << i;
        EXPECT_DOUBLE_EQ(markers[i].seconds, events[i].beat * 0.5) << i;
    }
    EXPECT_FALSE(markers[5].shown) << "an unknown event has no marker";
}

TEST(StripModel, ASetRunsToTheNextOfItsKindOrTheTrackEnd)
{
    const auto data = withGrid(120.0, 0.0); // a beat is 0.5 s
    auto withPath = of(a3t::EventType::setpos, 0, 1.0);
    withPath.path = {{1.0, 10.0, 0.0}, {2.0, 20.0, 0.0}};
    const std::vector<a3t::Event> events{withPath, of(a3t::EventType::setpos, 1, 3.0),
                                         of(a3t::EventType::setpos, 0, 5.0), of(a3t::EventType::setwidth, 0, 6.0)};
    const auto markers = stripMarkers(events, data, 10.0);

    ASSERT_EQ(markers.size(), 4u);
    EXPECT_DOUBLE_EQ(markers[0].runEndSeconds, 2.5) << "to the stem's next setpos, not stem 1's";
    EXPECT_DOUBLE_EQ(markers[0].pathEndSeconds, 1.5) << "its path's last point";
    EXPECT_DOUBLE_EQ(markers[1].runEndSeconds, 10.0) << "the last one runs to the track's end";
    EXPECT_DOUBLE_EQ(markers[1].pathEndSeconds, markers[1].seconds) << "no path";
    EXPECT_DOUBLE_EQ(markers[3].runEndSeconds, 10.0) << "a width runs on beside the positions";
}

TEST(StripModel, AShotRunsItsBars)
{
    const auto markers = stripMarkers({shot(2, 2.0)}, withGrid(120.0, 0.0), 60.0);
    ASSERT_EQ(markers.size(), 1u);
    EXPECT_DOUBLE_EQ(markers[0].runEndSeconds, 1.0 + 4 * 4 * 0.5) << "4 bars of 4 beats";
}

TEST(StripModel, AnInactiveEventRunsNothing)
{
    auto pos = of(a3t::EventType::setpos, 0, 1.0);
    pos.path = {{2.0, 20.0, 0.0}};
    pos.active = false;
    auto quiet = shot(1, 1.0);
    quiet.active = false;
    const auto markers = stripMarkers({pos, quiet}, withGrid(120.0, 0.0), 60.0);

    ASSERT_EQ(markers.size(), 2u);
    for (const auto& m : markers)
    {
        EXPECT_TRUE(m.shown);
        EXPECT_FALSE(m.marker.active);
        EXPECT_DOUBLE_EQ(m.runEndSeconds, m.seconds);
        EXPECT_DOUBLE_EQ(m.pathEndSeconds, m.seconds);
    }
}

TEST(StripModel, WithoutAGridNoMarkerIsShown)
{
    const auto markers = stripMarkers({shot(0, 1.0), of(a3t::EventType::setpos, 0, 2.0)}, a3t::A3tData{}, 60.0);
    ASSERT_EQ(markers.size(), 2u);
    EXPECT_FALSE(markers[0].shown);
    EXPECT_FALSE(markers[1].shown);
}

// Tunes edits every kind, so a click finds a pos or width marker too (the deck's hit test takes
// shots only).
TEST(StripModel, MarkerAtHitsEveryKind)
{
    const auto data = withGrid(60.0, 0.0);         // a beat is a second
    const eventmarkers::Window window{0.0, 0.01, 800.0f, 400.0f}; // 100 px a second, lanes 100 px high
    const std::vector<a3t::Event> events{shot(1, 1.0), of(a3t::EventType::setpos, 2, 3.0),
                                         of(a3t::EventType::resetwidth, 0, 5.0)};
    const auto markers = stripMarkers(events, data, 60.0);

    EXPECT_EQ(markerAt(markers, 100.0f, 150.0f, window), 0) << "a shot in its lane's middle";
    EXPECT_EQ(markerAt(markers, 300.0f, 195.0f, window), 1) << "a pos on its lane's top edge";
    EXPECT_EQ(markerAt(markers, 500.0f, 105.0f, window), 2) << "a width on its lane's bottom edge";
    EXPECT_EQ(markerAt(markers, 700.0f, 150.0f, window), -1) << "nothing there";
}

TEST(StripModel, MarkerAtTakesTheNearest)
{
    const auto data = withGrid(60.0, 0.0);
    const eventmarkers::Window window{0.0, 0.01, 800.0f, 400.0f};
    // A shot and a pos of one stem on one beat: the pos sits on the lane's top edge (y 100), the
    // shot in its middle (y 150).
    const auto markers = stripMarkers({of(a3t::EventType::setpos, 1, 2.0), shot(1, 2.0)}, data, 60.0);

    EXPECT_EQ(markerAt(markers, 200.0f, 108.0f, window), 0);
    EXPECT_EQ(markerAt(markers, 200.0f, 140.0f, window), 1);
}

TEST(StripModel, MarkerAtSkipsHiddenMarkers)
{
    const eventmarkers::Window window{0.0, 0.01, 800.0f, 400.0f};
    const auto markers = stripMarkers({shot(0, 1.0)}, a3t::A3tData{}, 60.0);
    EXPECT_EQ(markerAt(markers, 100.0f, 50.0f, window), -1);
}

// REC rebuilds the markers on every recorded point: the model's tables (about 0.28 MB each) and
// the marker list are kept and filled again, not made anew.
TEST(StripModel, TheBuilderReusesItsBuffers)
{
    const auto data = withGrid(120.0, 0.0);
    StripMarkerBuilder builder;
    const auto* positions = builder.positionTable();
    const auto* widths = builder.widthTable();

    std::vector<a3t::Event> events{of(a3t::EventType::setpos, 0, 1.0), shot(1, 2.0), of(a3t::EventType::setwidth, 2, 3.0)};
    const auto* list = builder.build(events, data, 60.0).data();
    events[0].beat = 1.5; // a recorded point moves an event; the count stays
    const auto& again = builder.build(events, data, 60.0);

    EXPECT_EQ(again.data(), list) << "the list keeps its storage";
    EXPECT_EQ(builder.positionTable(), positions);
    EXPECT_EQ(builder.widthTable(), widths);
    ASSERT_EQ(again.size(), 3u);
    EXPECT_DOUBLE_EQ(again[0].seconds, 0.75) << "and holds the new values";
    events.pop_back();
    EXPECT_EQ(builder.build(events, data, 60.0).size(), 2u) << "fewer events, fewer markers";
}

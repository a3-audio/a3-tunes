// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "ui/HotCues.h"
#include "ui/StripModel.h"
#include "CueRoles.h"

#include <gtest/gtest.h>
#include <juce_gui_basics/juce_gui_basics.h>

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

namespace
{
juce::MouseWheelDetails wheelOf(float deltaX, float deltaY, bool smooth = false, bool reversed = false)
{
    juce::MouseWheelDetails wheel{};
    wheel.deltaX = deltaX;
    wheel.deltaY = deltaY;
    wheel.isSmooth = smooth;
    wheel.isReversed = reversed;
    wheel.isInertial = false;
    return wheel;
}
constexpr float notch = 50.0f / 256.0f; // one click of a mouse wheel, as JUCE reports it
const juce::ModifierKeys none;
const juce::ModifierKeys shift(juce::ModifierKeys::shiftModifier);
const juce::ModifierKeys ctrl(juce::ModifierKeys::ctrlModifier);
} // namespace

TEST(StripModel, ThePlainWheelScrollsInTime)
{
    // A mouse wheel, or two fingers up and down: wheel down (negative deltaY) brings what is later into view.
    const auto forward = wheelScrollSeconds(wheelOf(0.0f, -notch), none, 16.0);
    ASSERT_TRUE(forward.has_value());
    EXPECT_GT(*forward, 0.0);
    EXPECT_LT(*forward, 16.0 * 0.25) << "a notch moves a small part of the view";
    const auto back = wheelScrollSeconds(wheelOf(0.0f, notch), none, 16.0);
    ASSERT_TRUE(back.has_value());
    EXPECT_DOUBLE_EQ(*back, -*forward);
    EXPECT_TRUE(wheelScrollSeconds(wheelOf(0.0f, -0.05f, true), none, 16.0).has_value()) << "a touchpad's smooth delta";
}

TEST(StripModel, ASidewaysTouchpadSwipeScrollsInTime)
{
    // Fingers to the left (negative deltaX) bring what is later into view, as in a JUCE Viewport.
    const auto later = wheelScrollSeconds(wheelOf(-0.1f, 0.0f, true), none, 16.0);
    ASSERT_TRUE(later.has_value());
    EXPECT_GT(*later, 0.0);
    const auto earlier = wheelScrollSeconds(wheelOf(0.1f, 0.0f, true), none, 16.0);
    ASSERT_TRUE(earlier.has_value());
    EXPECT_DOUBLE_EQ(*earlier, -*later);
    // A swipe that is mostly sideways goes by its sideways part.
    EXPECT_EQ(wheelScrollSeconds(wheelOf(-0.1f, 0.02f, true), none, 16.0), later);
}

TEST(StripModel, CtrlAndTheWheelIsNoScroll)
{
    // Ctrl + wheel (or Ctrl + two fingers up and down) zooms (zoomedSpan): never a scroll as well.
    EXPECT_FALSE(wheelScrollSeconds(wheelOf(0.0f, notch), ctrl, 16.0).has_value());
    EXPECT_FALSE(wheelScrollSeconds(wheelOf(0.0f, -0.05f, true), ctrl, 16.0).has_value());
    EXPECT_FALSE(wheelScrollSeconds(wheelOf(-0.1f, 0.0f, true), ctrl, 16.0).has_value()) << "not even sideways";
}

TEST(StripModel, ShiftAndTheWheelScrollsLikeThePlainWheel)
{
    EXPECT_EQ(wheelScrollSeconds(wheelOf(0.0f, -notch), shift, 16.0), wheelScrollSeconds(wheelOf(0.0f, -notch), none, 16.0));
    EXPECT_TRUE(wheelScrollSeconds(wheelOf(0.0f, -notch), shift, 16.0).has_value());
}

TEST(StripModel, NothingMovedIsNoScroll)
{
    EXPECT_FALSE(wheelScrollSeconds(wheelOf(0.0f, 0.0f), none, 16.0).has_value());
}

TEST(StripModel, AStepIsAShareOfTheView)
{
    const auto wide = wheelScrollSeconds(wheelOf(0.0f, -notch), none, 64.0);
    const auto close = wheelScrollSeconds(wheelOf(0.0f, -notch), none, 8.0);
    ASSERT_TRUE(wide && close);
    EXPECT_DOUBLE_EQ(*wide, *close * 8.0);
}

TEST(StripModel, AReversedWheelScrollsTheSameWayAsAViewport)
{
    // isReversed tells the device's direction (natural scrolling); the deltas already say where the content goes,
    // which is all JUCE's Viewport reads. The view follows the deltas, the flag does not turn it around.
    EXPECT_EQ(wheelScrollSeconds(wheelOf(-0.1f, 0.0f, true, true), none, 16.0),
              wheelScrollSeconds(wheelOf(-0.1f, 0.0f, true, false), none, 16.0));
    EXPECT_EQ(wheelScrollSeconds(wheelOf(0.0f, -notch, false, true), none, 16.0),
              wheelScrollSeconds(wheelOf(0.0f, -notch, false, false), none, 16.0));
}

TEST(StripModel, AFollowingViewStandsAtThePlayheadUntilScrolled)
{
    FollowingView view;
    EXPECT_DOUBLE_EQ(view.anchor(5.0, 20.0), 5.0);
    view.scrollBy(2.0, 5.0, 20.0);
    EXPECT_DOUBLE_EQ(view.anchor(5.0, 20.0), 7.0);
    EXPECT_DOUBLE_EQ(view.anchor(6.0, 20.0), 8.0) << "it travels with the playhead at its distance";
    view.recentre();
    EXPECT_DOUBLE_EQ(view.anchor(6.0, 20.0), 6.0);
}

TEST(StripModel, AFollowingViewStaysWithinTheTrack)
{
    FollowingView view;
    view.scrollBy(100.0, 5.0, 20.0);
    EXPECT_DOUBLE_EQ(view.anchor(5.0, 20.0), 20.0);
    view.scrollBy(-100.0, 5.0, 20.0);
    EXPECT_DOUBLE_EQ(view.anchor(5.0, 20.0), 0.0);
    FollowingView none;
    none.scrollBy(3.0, 5.0, 0.0);
    EXPECT_DOUBLE_EQ(none.anchor(5.0, 0.0), 5.0) << "no track: nothing to scroll";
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

// Tunes edits every kind, so a click finds a pos or width block too (the deck's hit test takes
// shots only). The strip draws a block from the event's start to its end, in a row of its own per kind.
TEST(StripModel, MarkerAtHitsEveryKind)
{
    const auto data = withGrid(60.0, 0.0);         // a beat is a second
    const eventmarkers::Window window{0.0, 0.01, 800.0f, 400.0f}; // 100 px a second, lanes 100 px high
    const std::vector<a3t::Event> events{shot(1, 1.0), of(a3t::EventType::setpos, 2, 3.0),
                                         of(a3t::EventType::resetwidth, 0, 5.0)};
    const auto markers = stripMarkers(events, data, 60.0);
    const auto laneHeight = 100.0f, block = laneHeight * eventmarkers::blockHeightShare;

    EXPECT_EQ(markerAt(markers, 110.0f, laneHeight + laneHeight * 0.39f + block * 0.5f, window), 0) << "a shot in its lane's shot row";
    EXPECT_EQ(markerAt(markers, 310.0f, 2.0f * laneHeight + laneHeight * 0.04f + block * 0.5f, window), 1)
        << "a pos in its lane's top row";
    EXPECT_EQ(markerAt(markers, 501.0f, laneHeight * 0.74f + block * 0.5f, window), 2) << "a width reset: a tick at its time";
    EXPECT_EQ(markerAt(markers, 700.0f, 190.0f, window), -1) << "nothing there: the shot's row is above";
}

TEST(StripModel, MarkerAtFindsTheBlockAlongItsWholeLength)
{
    const auto data = withGrid(60.0, 0.0);
    const eventmarkers::Window window{0.0, 0.01, 800.0f, 400.0f};
    const auto markers = stripMarkers({shot(1, 1.0)}, data, 60.0);   // an orbit runs several bars from 1 s
    ASSERT_TRUE(markers[0].shown);
    ASSERT_GT(markers[0].runEndSeconds, markers[0].seconds + 1.0);
    const auto y = 100.0f + 100.0f * 0.34f + 5.0f;
    ASSERT_GT(markers[0].runEndSeconds, 4.0);
    EXPECT_EQ(markerAt(markers, 400.0f, y, window), 0) << "3 s into the run, far from the start";
    EXPECT_EQ(markerAt(markers, 50.0f, y, window), -1) << "before it starts";
}

// Overlapping runs of different kinds sit in rows of their own, so each can be hit.
TEST(StripModel, MarkerAtSeparatesAPosAndAShotOnOneBeat)
{
    const auto data = withGrid(60.0, 0.0);
    const eventmarkers::Window window{0.0, 0.01, 800.0f, 400.0f};
    const auto markers = stripMarkers({of(a3t::EventType::setpos, 1, 2.0), shot(1, 2.0)}, data, 60.0);

    EXPECT_EQ(markerAt(markers, 210.0f, 100.0f + 10.0f, window), 0);
    EXPECT_EQ(markerAt(markers, 210.0f, 100.0f + 50.0f, window), 1);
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

TEST(StripModel, RunBarsCountsTheRunInBarsOfTheGrid)
{
    auto data = withGrid(120.0, 0.0); // a bar is 2 s
    StripMarker m;
    m.shown = true;
    m.seconds = 1.0;
    m.runEndSeconds = 9.0;
    EXPECT_DOUBLE_EQ(runBars(data, m), 4.0);
    m.runEndSeconds = m.seconds;
    EXPECT_DOUBLE_EQ(runBars(data, m), 0.0) << "no length: a tick";
    m.runEndSeconds = 9.0;
    data.analysis.grid->beatsPerBar = 3;
    EXPECT_NEAR(runBars(data, m), 8.0 / 1.5, 1e-9);
    EXPECT_DOUBLE_EQ(runBars(a3t::A3tData{}, m), 0.0) << "without a grid";
}

// The label under the playhead counts the run's bars still to come, the bar the playhead is in included.
TEST(StripModel, BarsLeftCountsDownTheRunsRemainingBars)
{
    auto data = withGrid(120.0, 0.0); // a bar is 2 s
    StripMarker m;
    m.shown = true;
    m.seconds = 1.0;
    m.runEndSeconds = 9.0; // 4 bars
    EXPECT_EQ(barsLeft(data, m, 1.0), 4);
    EXPECT_EQ(barsLeft(data, m, 2.9), 4);
    EXPECT_EQ(barsLeft(data, m, 3.1), 3);
    EXPECT_EQ(barsLeft(data, m, 8.9), 1) << "the last bar reads 1, never 0";
    EXPECT_EQ(barsLeft(data, m, 0.5), 0) << "not started";
    EXPECT_EQ(barsLeft(data, m, 9.0), 0) << "over";
    EXPECT_EQ(barsLeft(a3t::A3tData{}, m, 3.0), 0) << "without a grid";
    m.runEndSeconds = m.seconds;
    EXPECT_EQ(barsLeft(data, m, 1.0), 0) << "a tick has no run";
}

// The label under the playhead counts the run down as bars.beats (decided 2026-12-13): the bars still to come after
// this one, a dot, and the beat of this bar counting 4 3 2 1; a 2-bar run reads 2, 1.4 1.3 1.2 1.1, 0.4 0.3 0.2 0.1.
TEST(StripModel, CountdownTextCountsBarsAndBeatsDown)
{
    auto data = withGrid(120.0, 0.0); // a beat is 0.5 s, a bar 2 s
    StripMarker m;
    m.shown = true;
    m.seconds = 1.0;
    m.runEndSeconds = 5.0; // 2 bars
    const std::pair<double, const char*> steps[] = {{1.0, "2"},   {1.1, "1.4"}, {1.6, "1.3"}, {2.1, "1.2"}, {2.6, "1.1"},
                                                    {3.1, "0.4"}, {3.6, "0.3"}, {4.1, "0.2"}, {4.6, "0.1"}, {4.99, "0.1"}};
    for (const auto& [seconds, text] : steps)
        EXPECT_EQ(countdownText(data, m, seconds), text) << seconds;
    EXPECT_EQ(countdownText(data, m, 0.5), "") << "not started";
    EXPECT_EQ(countdownText(data, m, 5.0), "") << "over";
    EXPECT_EQ(countdownText(a3t::A3tData{}, m, 3.0), "") << "without a grid";
    m.runEndSeconds = m.seconds;
    EXPECT_EQ(countdownText(data, m, 1.0), "") << "a tick has no run";
    m.runEndSeconds = 4.0; // 6 beats: a bar and a half
    EXPECT_EQ(countdownText(data, m, 1.1), "1.2") << "5 beats whole left: 1 bar after this one, its second beat";
    EXPECT_EQ(countdownText(data, m, 1.0), "1.3") << "a run of whole beats that is no whole bar still shows a beat";
}

TEST(StripModel, BarLabelsAreEveryNthBarFarEnoughApart)
{
    const auto data = withGrid(120.0, 0.5); // a bar is 2 s, bar 1 at 0.5 s
    const auto sparse = barLabels(data, 0.0, 20.0, 3.0);
    ASSERT_GE(sparse.size(), 3u);
    EXPECT_EQ(sparse[0].bar, 1);
    EXPECT_NEAR(sparse[0].seconds, 0.5, 1e-9);
    EXPECT_EQ(sparse[1].bar, 3) << "every second bar: 4 s >= 3 s";
    EXPECT_NEAR(sparse[1].seconds, 4.5, 1e-9);

    const auto dense = barLabels(data, 0.0, 20.0, 1.0);
    EXPECT_EQ(dense[1].bar, 2);
    EXPECT_TRUE(barLabels(a3t::A3tData{}, 0.0, 20.0, 1.0).empty()) << "without a grid";
    for (const auto& label : barLabels(data, 0.0, 20.0, 1.0))
    {
        EXPECT_GE(label.seconds, 0.0);
        EXPECT_LE(label.seconds, 20.0);
    }
}

TEST(StripModel, BarLabelsSkipTimeBeforeTheFirstBar)
{
    const auto data = withGrid(120.0, 5.0);
    const auto labels = barLabels(data, 0.0, 12.0, 1.0);
    ASSERT_FALSE(labels.empty());
    EXPECT_EQ(labels.front().bar, 1);
    EXPECT_NEAR(labels.front().seconds, 5.0, 1e-9);
}

TEST(StripModel, FlagsAreThePhrasesAndTheCuesInTimeOrder)
{
    a3t::A3tData data;
    a3t::Phrase build;
    build.kind = a3t::Phrase::Kind::up;
    build.start = 20.0;
    build.label = "Build";
    a3t::Phrase intro;
    intro.kind = a3t::Phrase::Kind::intro;
    intro.start = 0.0;
    data.phrases = {build, intro};
    a3t::Cue hot;
    hot.kind = a3t::Cue::Kind::hot;
    hot.slot = 2;
    hot.time = 10.0;
    a3t::Cue memory;
    memory.kind = a3t::Cue::Kind::memory;
    memory.time = 5.0;
    memory.name = "Drop";
    data.cues = {hot, memory};

    const auto flags = stripFlags(data);
    ASSERT_EQ(flags.size(), 4u);
    EXPECT_EQ(flags[0].text, "Intro") << "a phrase without a label is named by its kind";
    EXPECT_EQ(flags[0].kind, StripFlag::Kind::section);
    EXPECT_EQ(flags[1].text, "Drop");
    EXPECT_EQ(flags[1].kind, StripFlag::Kind::cue);
    EXPECT_EQ(flags[2].text, "C") << "a hot cue is its pad's letter";
    EXPECT_EQ(flags[3].text, "Build");
    EXPECT_TRUE(stripFlags(a3t::A3tData{}).empty());
}

TEST(StripModel, ACueFlagCarriesTheCuesOwnColourAndOtherFlagsNone)
{
    a3t::Phrase intro;
    a3t::Cue hot;
    hot.kind = a3t::Cue::Kind::hot;
    hot.slot = 0;
    hot.time = 1.0;
    hot.colour = "#2040ff";
    a3t::Cue green;
    green.kind = a3t::Cue::Kind::hot;
    green.slot = 1;
    green.time = 2.0;
    a3t::Cue memory;
    memory.kind = a3t::Cue::Kind::memory;
    memory.time = 3.0;
    memory.colour = "#ff0000";
    const auto flags = stripFlags({intro}, {hot, green, memory});
    ASSERT_EQ(flags.size(), 4u);
    EXPECT_FALSE(flags[0].colour.has_value()) << "a phrase: the section green";
    EXPECT_EQ(flags[1].colour, juce::Colour(0xff2040ff));
    EXPECT_EQ(flags[2].colour, HotCues::defaultColour()) << "a hot cue without a colour: the pad green";
    EXPECT_FALSE(flags[3].colour.has_value()) << "a memory cue keeps the orange";
}

// The chip is small text: about half its block's height, and it gives way, whole to glyph to nothing,
// rather than spill over the block or its neighbour (maintainer, 2026-12-07: "zu fett").
TEST(StripModel, ChipTextIsAboutHalfItsBlocksHeight)
{
    EXPECT_LE(chipFontHeight(40.0f), 40.0f * 0.5f + 0.001f);
    EXPECT_GE(chipFontHeight(40.0f), 40.0f * 0.4f);
    EXPECT_FLOAT_EQ(chipFontHeight(80.0f), 2.0f * chipFontHeight(40.0f)) << "a share, not a size";
}

TEST(StripModel, ChipGivesWayFromWholeToGlyphToNothing)
{
    const auto padding = 4.0f;
    EXPECT_EQ(chipFit(100.0f, 10.0f, 120.0f, padding), ChipFit::full);
    EXPECT_EQ(chipFit(100.0f, 10.0f, 100.0f + padding, padding), ChipFit::full) << "exactly fits";
    EXPECT_EQ(chipFit(100.0f, 10.0f, 60.0f, padding), ChipFit::glyphOnly) << "no room for the name, room for the glyph";
    EXPECT_EQ(chipFit(100.0f, 10.0f, 14.0f, padding), ChipFit::glyphOnly) << "exactly the glyph";
    EXPECT_EQ(chipFit(100.0f, 10.0f, 13.9f, padding), ChipFit::none) << "not even the glyph";
    EXPECT_EQ(chipFit(100.0f, 10.0f, -5.0f, padding), ChipFit::none);
}

TEST(StripModel, TheChipBackingHugsTheTextInsideTheBlock)
{
    const juce::Rectangle<float> block(100.0f, 20.0f, 400.0f, 20.0f);
    const auto padding = 6.0f;
    const auto backing = chipBackingRect(block, 80.0f, padding);
    EXPECT_TRUE(block.contains(backing));
    EXPECT_GE(backing.getWidth(), 80.0f + padding) << "covers the text, from just left of it to just right";
    EXPECT_LT(backing.getWidth(), 80.0f + 2.5f * padding) << "a pill round the text, not the whole block";
    EXPECT_LT(backing.getX(), block.getX() + padding) << "starts left of the text";
    EXPECT_FLOAT_EQ(backing.getHeight(), block.getHeight());

    const auto narrow = chipBackingRect(juce::Rectangle<float>(100.0f, 20.0f, 30.0f, 20.0f), 80.0f, padding);
    EXPECT_LE(narrow.getRight(), 130.0f + 0.001f) << "never past the block's end";
}

TEST(StripModel, TheNowTagIsASmallOutlinedChip)
{
    const auto tag = nowTagRect(juce::Rectangle<float>(100.0f, 20.0f, 400.0f, 40.0f));
    EXPECT_LE(tag.getHeight(), 40.0f * 0.6f + 0.001f);
    EXPECT_LE(tag.getWidth(), 40.0f * 2.5f + 0.001f);
    EXPECT_TRUE(juce::Rectangle<float>(100.0f, 20.0f, 400.0f, 40.0f).contains(tag)) << "inside its block";
    EXPECT_NEAR(tag.getCentreY(), 40.0f, 0.01f) << "centred in the block";
    EXPECT_GT(tag.getX(), 100.0f + 200.0f) << "at the block's right end";
}

// Every waveform view draws a column through this one function, so a silent column is a baseline in all of them.
TEST(PeakColumnRect, SilenceIsOneWholePixelRowAtTheCentre)
{
    const auto r = peakColumnRect(7.0f, 50.4f, 0.5f, 0, 0);
    EXPECT_FLOAT_EQ(r.getX(), 7.0f);
    EXPECT_FLOAT_EQ(r.getWidth(), 1.0f);
    EXPECT_FLOAT_EQ(r.getY(), 50.0f);
    EXPECT_FLOAT_EQ(r.getHeight(), 1.0f);
}

TEST(PeakColumnRect, ASpanRunsFromHighToLowAroundTheCentre)
{
    const auto r = peakColumnRect(0.0f, 100.0f, 0.5f, -40, 60);
    EXPECT_FLOAT_EQ(r.getY(), 70.0f);
    EXPECT_FLOAT_EQ(r.getHeight(), 50.0f);
}

TEST(PeakColumnRect, ATinyButNonZeroSpanStillGetsOneRow)
{
    const auto r = peakColumnRect(0.0f, 100.0f, 0.01f, 0, 1);
    EXPECT_FLOAT_EQ(r.getHeight(), 1.0f);
}

TEST(PeakColumnRect, TheFullRangeStaysInsideTheLaneItsScaleDescribes)
{
    const float half = 20.0f, centre = 30.0f;
    const auto r = peakColumnRect(0.0f, centre, half / 127.0f, -127, 127);
    EXPECT_GE(r.getY(), centre - half - 0.001f);
    EXPECT_LE(r.getBottom(), centre + half + 0.001f);
}

TEST(PeakColumnRect, ASilentStemOfAWaveformGivesTheBaselineAndAColumnOutsideTheTrackToo)
{
    a3t::Waveform waveform;
    waveform.tracks = 2;
    waveform.columnsPerSecond = 10;
    waveform.peaks.assign((size_t)2 * 4 * 2, 0);
    const auto [low, high] = peakRange(waveform, 1, 0, 4);
    EXPECT_EQ(low, 0);
    EXPECT_EQ(high, 0);
    EXPECT_FLOAT_EQ(peakColumnRect(0.0f, 10.0f, 1.0f, low, high).getHeight(), 1.0f);
}

// A cue flag carries its pad letter and its name apart (the marker draws the letter, the name where there is
// room), and a hot cue without a colour takes its role's by its name (CueRoles.h).
TEST(StripModel, ACueFlagCarriesLetterNameAndItsRolesColour)
{
    a3t::Cue drop;
    drop.kind = a3t::Cue::Kind::hot;
    drop.slot = 3;
    drop.time = 1.0;
    drop.name = "DROP";
    a3t::Cue memory;
    memory.kind = a3t::Cue::Kind::memory;
    memory.time = 2.0;
    const auto flags = stripFlags({}, {drop, memory});
    ASSERT_EQ(flags.size(), 2u);
    EXPECT_EQ(flags[0].letter, "D");
    EXPECT_EQ(flags[0].name, "DROP");
    EXPECT_EQ(flags[0].colour, juce::Colour(cueroles::colourOf(cueroles::Role::drop)));
    EXPECT_EQ(flags[1].letter, "CUE");
    EXPECT_EQ(flags[1].name, "");
}

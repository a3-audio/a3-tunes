// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
// The handles on the EDIT lanes' blocks (maintainer, 2026-12-21): the strip's part. A press grabs a shot's start edge,
// its end edge or its body, the drag shows the block where it would go, the release hands the new span on.
#include "ui/EventDrag.h"
#include "ui/Palette.h"
#include "ui/WaveformStrip.h"
#include "TinyA3mkv.h"
#include "UiTestImages.h"

#include <gtest/gtest.h>

using eventdrag::Zone;

namespace
{
// The tiny grid: 120 bpm, the first beat at 0.5 s.
double secondsOfBeat(double beat)
{
    return 0.5 + 0.5 * beat;
}

struct Dragged
{
    int index = -1;
    Zone zone = Zone::none;
    eventdrag::Span span;
    int calls = 0;
};

struct Handles : ::testing::Test
{
    tiny::TempDir temp;
    WaveformStrip strip;
    Dragged dragged;

    void SetUp() override
    {
        tiny::Spec spec;
        spec.seconds = 20.0; // beats 0 .. 39
        auto shot = tiny::shot(0, 8.0);
        shot.bars = 2.0; // beats 8 .. 16
        a3t::Event position;
        position.type = a3t::EventType::setpos;
        position.stem = 1;
        position.beat = 10.0;
        spec.events = {shot, position};
        auto loaded = loadTrack(tiny::write(temp.dir, "handles", spec));
        ASSERT_NE(loaded.track, nullptr) << loaded.error;
        strip.setNameColumn(false);
        strip.setDeckLanes(true);
        strip.setTrack(loaded.track);
        strip.setBounds(0, 0, 1600, 300);
        strip.setSpanSeconds(16.0);
        strip.setPlayheadSeconds(secondsOfBeat(12.0));
        strip.canDragEvent = [](int) { return true; };
        strip.onEventDragged = [this](int index, Zone zone, eventdrag::Span span) {
            dragged = {index, zone, span, dragged.calls + 1};
        };
    }

    float xOfBeat(double beat) const { return strip.xForSeconds(secondsOfBeat(beat)); }
    float pxPerBeat() const { return xOfBeat(1.0) - xOfBeat(0.0); }
    juce::Point<float> body(int index) const { return strip.blockBounds(index).getCentre(); }
    juce::Point<float> startEdge(int index) const
    {
        const auto block = strip.blockBounds(index);
        return {block.getX() + 1.0f, block.getCentreY()};
    }
    juce::Point<float> endEdge(int index) const
    {
        const auto block = strip.blockBounds(index);
        return {block.getRight() - 1.0f, block.getCentreY()};
    }
    // A drag from `from` by `beats` to the right, released there.
    void drag(juce::Point<float> from, double beats, juce::ModifierKeys mods = {})
    {
        strip.pressAt(from, mods);
        const auto to = from.translated((float)(beats * pxPerBeat()), 0.0f);
        strip.dragTo(to, mods);
        strip.releaseAt(to, mods);
    }
};
} // namespace

TEST_F(Handles, AShotHasTwoEdgesAndABodyAPositionOnlyABody)
{
    ASSERT_FALSE(strip.blockBounds(0).isEmpty());
    EXPECT_EQ(strip.zoneAt(startEdge(0)), Zone::start);
    EXPECT_EQ(strip.zoneAt(body(0)), Zone::body);
    EXPECT_EQ(strip.zoneAt(endEdge(0)), Zone::end);
    ASSERT_FALSE(strip.blockBounds(1).isEmpty());
    EXPECT_EQ(strip.zoneAt(startEdge(1)), Zone::body) << "a position runs until the next: no length to change";
    EXPECT_EQ(strip.zoneAt(body(1)), Zone::body);
    EXPECT_EQ(strip.zoneAt({xOfBeat(30.0), body(0).y}), Zone::none) << "off every block";
}

TEST_F(Handles, WithoutTheWindowsLeaveThereIsNoHandle)
{
    strip.canDragEvent = nullptr;
    EXPECT_EQ(strip.zoneAt(body(0)), Zone::none);
    drag(body(0), 3.0);
    EXPECT_EQ(dragged.calls, 0);
    EXPECT_EQ(strip.selectedEvent(), 0) << "the press still selects, as a click";
    strip.canDragEvent = [](int) { return false; };
    EXPECT_EQ(strip.zoneAt(body(0)), Zone::none) << "the window refuses (read-only, no grid)";
}

TEST_F(Handles, ABodyDragMovesTheShotInWholeBeats)
{
    const auto from = body(0);
    strip.pressAt(from);
    EXPECT_TRUE(strip.dragging());
    EXPECT_EQ(strip.selectedEvent(), 0) << "the press selects the block";
    strip.dragTo(from.translated(3.3f * pxPerBeat(), 0.0f));
    EXPECT_NEAR(strip.blockBounds(0).getX(), xOfBeat(11.0), 1.0f) << "shown where it would go";
    EXPECT_NEAR(strip.blockBounds(0).getWidth(), 8.0f * pxPerBeat(), 1.0f) << "its length kept";
    strip.releaseAt(from.translated(3.3f * pxPerBeat(), 0.0f));
    EXPECT_FALSE(strip.dragging());
    EXPECT_EQ(dragged.calls, 1);
    EXPECT_EQ(dragged.index, 0);
    EXPECT_EQ(dragged.zone, Zone::body);
    EXPECT_EQ(dragged.span, (eventdrag::Span{11.0, 2.0}));
    EXPECT_DOUBLE_EQ(strip.shownEvents()[0].beat, 8.0) << "the events as they were, until the window gives new ones";
}

TEST_F(Handles, AltDragsTheBodyFreely)
{
    drag(body(0), 3.5, juce::ModifierKeys(juce::ModifierKeys::altModifier));
    ASSERT_EQ(dragged.calls, 1);
    EXPECT_NEAR(dragged.span.beat, 11.5, 0.05);
}

TEST_F(Handles, TheEndEdgeChangesTheLengthAndTheStartStays)
{
    drag(endEdge(0), 9.0); // 17 beats: 4 bars
    ASSERT_EQ(dragged.calls, 1);
    EXPECT_EQ(dragged.zone, Zone::end);
    EXPECT_EQ(dragged.span, (eventdrag::Span{8.0, 4.0}));
}

TEST_F(Handles, TheStartEdgeChangesTheStartAndTheEndStays)
{
    drag(startEdge(0), 6.0); // 16 - 14 = 2 beats: 1/2 bar
    ASSERT_EQ(dragged.calls, 1);
    EXPECT_EQ(dragged.zone, Zone::start);
    EXPECT_EQ(dragged.span, (eventdrag::Span{14.0, 0.5}));
}

TEST_F(Handles, ThePositionsBodyMovesToo)
{
    drag(body(1), -2.0);
    ASSERT_EQ(dragged.calls, 1);
    EXPECT_EQ(dragged.index, 1);
    EXPECT_DOUBLE_EQ(dragged.span.beat, 8.0);
}

TEST_F(Handles, ABodyDragStopsAtTheTracksEnd)
{
    drag(body(0), 200.0);
    ASSERT_EQ(dragged.calls, 1);
    EXPECT_DOUBLE_EQ(dragged.span.beat, 31.0) << "the 8 beats end at the last beat, 39";
}

TEST_F(Handles, APressWithoutAMoveChangesNothing)
{
    strip.pressAt(body(0));
    strip.releaseAt(body(0));
    EXPECT_EQ(dragged.calls, 0);
}

TEST_F(Handles, EscapeDropsTheDrag)
{
    const auto from = body(0);
    strip.pressAt(from);
    strip.dragTo(from.translated(4.0f * pxPerBeat(), 0.0f));
    EXPECT_TRUE(strip.cancelDrag());
    EXPECT_FALSE(strip.dragging());
    EXPECT_NEAR(strip.blockBounds(0).getX(), xOfBeat(8.0), 1.0f) << "back where it was";
    strip.releaseAt(from.translated(4.0f * pxPerBeat(), 0.0f));
    EXPECT_EQ(dragged.calls, 0) << "the release after Escape changes nothing";
    EXPECT_FALSE(strip.cancelDrag()) << "nothing to drop";
}

// X gives a touch twice: the touch, then its emulated mouse 2 ms later, each with its own press, moves and release.
TEST_F(Handles, TheSecondPointerOfATouchIsNotASecondDrag)
{
    const auto from = body(0);
    const auto to = from.translated(2.0f * pxPerBeat(), 0.0f);
    strip.pressAt(from, {}, 1);
    strip.pressAt(from, {}, 2);
    strip.dragTo(to, {}, 1);
    strip.dragTo(to.translated(5.0f * pxPerBeat(), 0.0f), {}, 2); // ignored: not the drag's
    EXPECT_NEAR(strip.blockBounds(0).getX(), xOfBeat(10.0), 1.0f);
    strip.releaseAt(to, {}, 1);
    strip.releaseAt(to, {}, 2);
    EXPECT_EQ(dragged.calls, 1) << "one drag, one edit";
    EXPECT_DOUBLE_EQ(dragged.span.beat, 10.0);
}

TEST_F(Handles, NewEventsFromTheWindowEndTheDrag)
{
    strip.pressAt(body(0));
    strip.setEvents(strip.shownEvents());
    EXPECT_FALSE(strip.dragging());
}

// The selected shot carries its two grips, drawn over its block's edges; nothing marks them where no drag is allowed.
TEST_F(Handles, TheSelectedShotsGripsArePainted)
{
    strip.setSelectedEvent(0);
    const auto withGrips = strip.createComponentSnapshot(strip.getLocalBounds(), false, 1.0f);
    const auto grip = strip.handleArea(0, Zone::start);
    ASSERT_FALSE(grip.isEmpty());
    EXPECT_FALSE(strip.handleArea(0, Zone::end).isEmpty());
    EXPECT_TRUE(strip.handleArea(1, Zone::start).isEmpty()) << "a position has none";
    strip.canDragEvent = nullptr;
    EXPECT_TRUE(strip.handleArea(0, Zone::start).isEmpty());
    const auto without = strip.createComponentSnapshot(strip.getLocalBounds(), false, 1.0f);
    const auto inner = grip.reduced(grip.getWidth() * 0.3f, grip.getHeight() * 0.3f).toNearestInt();
    int differing = 0;
    for (int y = inner.getY(); y < inner.getBottom(); ++y)
        for (int x = inner.getX(); x < inner.getRight(); ++x)
            if (withGrips.getPixelAt(x, y) != without.getPixelAt(x, y))
                ++differing;
    EXPECT_GT(differing, inner.getWidth() * inner.getHeight() / 2) << "the grip is drawn over the block's edge";
}

// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
// The handles on an event's block (maintainer, 2026-12-21): the start edge, the end edge and the body, and what a drag
// of each makes of the event.
#include "ui/EventDrag.h"

#include <gtest/gtest.h>

using eventdrag::Zone;

namespace
{
const eventdrag::Limits track{0.0, 64.0, 4}; // 16 bars of 4
} // namespace

TEST(EventDrag, AWideBlockHasTwoEdgesOfAQuarterOfItsHeightAndABodyBetween)
{
    const juce::Rectangle<float> block(100.0f, 20.0f, 400.0f, 80.0f); // a quarter of 80 = 20 at each end
    EXPECT_FLOAT_EQ(eventdrag::edgeWidth(block), 20.0f);
    EXPECT_EQ(eventdrag::zoneAt(block, {101.0f, 60.0f}, true), Zone::start);
    EXPECT_EQ(eventdrag::zoneAt(block, {119.0f, 60.0f}, true), Zone::start);
    EXPECT_EQ(eventdrag::zoneAt(block, {121.0f, 60.0f}, true), Zone::body);
    EXPECT_EQ(eventdrag::zoneAt(block, {300.0f, 60.0f}, true), Zone::body);
    EXPECT_EQ(eventdrag::zoneAt(block, {479.0f, 60.0f}, true), Zone::body);
    EXPECT_EQ(eventdrag::zoneAt(block, {481.0f, 60.0f}, true), Zone::end);
    EXPECT_EQ(eventdrag::zoneAt(block, {499.0f, 60.0f}, true), Zone::end);
    EXPECT_EQ(eventdrag::zoneAt(block, {99.0f, 60.0f}, true), Zone::none) << "outside";
    EXPECT_EQ(eventdrag::zoneAt(block, {300.0f, 101.0f}, true), Zone::none) << "below";
}

TEST(EventDrag, AShortBlocksEdgesShrinkAndTheBodyKeepsHalfItsWidth)
{
    for (const auto width : {60.0f, 24.0f, 8.0f, 2.0f})
    {
        const juce::Rectangle<float> block(10.0f, 0.0f, width, 80.0f);
        const auto edge = eventdrag::edgeWidth(block);
        EXPECT_LE(edge, width * 0.25f + 0.001f) << width;
        EXPECT_GT(edge, 0.0f) << width;
        EXPECT_EQ(eventdrag::zoneAt(block, {block.getCentreX(), 40.0f}, true), Zone::body) << "the middle moves it, " << width;
        EXPECT_EQ(eventdrag::zoneAt(block, {block.getX() + edge * 0.5f, 40.0f}, true), Zone::start) << width;
        EXPECT_EQ(eventdrag::zoneAt(block, {block.getRight() - edge * 0.5f, 40.0f}, true), Zone::end) << width;
    }
}

TEST(EventDrag, APositionOrWidthBlockIsAllBody)
{
    const juce::Rectangle<float> block(100.0f, 20.0f, 400.0f, 80.0f);
    EXPECT_EQ(eventdrag::zoneAt(block, {101.0f, 60.0f}, false), Zone::body);
    EXPECT_EQ(eventdrag::zoneAt(block, {499.0f, 60.0f}, false), Zone::body);
    EXPECT_TRUE(eventdrag::edgeArea(block, Zone::start, false).isEmpty());
    EXPECT_EQ(eventdrag::edgeArea(block, Zone::start, true), juce::Rectangle<float>(100.0f, 20.0f, 20.0f, 80.0f));
    EXPECT_EQ(eventdrag::edgeArea(block, Zone::end, true), juce::Rectangle<float>(480.0f, 20.0f, 20.0f, 80.0f));
}

TEST(EventDrag, EdgesResizeAndTheBodyIsGrabbed)
{
    EXPECT_EQ(eventdrag::cursorFor(Zone::start), juce::MouseCursor::LeftRightResizeCursor);
    EXPECT_EQ(eventdrag::cursorFor(Zone::end), juce::MouseCursor::LeftRightResizeCursor);
    EXPECT_EQ(eventdrag::cursorFor(Zone::body), juce::MouseCursor::DraggingHandCursor);
    EXPECT_EQ(eventdrag::cursorFor(Zone::none), juce::MouseCursor::NormalCursor);
}

TEST(EventDrag, TheBodyMovesInWholeBeatsAndKeepsItsLength)
{
    const eventdrag::Span shot{8.0, 2.0};
    EXPECT_EQ(eventdrag::dragged(shot, true, Zone::body, 3.4, false, track), (eventdrag::Span{11.0, 2.0}));
    EXPECT_EQ(eventdrag::dragged(shot, true, Zone::body, -2.6, false, track), (eventdrag::Span{5.0, 2.0}));
    EXPECT_EQ(eventdrag::dragged(shot, true, Zone::body, 0.4, false, track), shot) << "a jitter moves nothing";
    const eventdrag::Span offBeat{8.3, 2.0};
    EXPECT_DOUBLE_EQ(eventdrag::dragged(offBeat, true, Zone::body, 1.2, false, track).beat, 9.3)
        << "by whole beats, as the BEAT keys: an off-beat event keeps its offset";
}

TEST(EventDrag, AFreeDragMovesTheBodyByAnyAmount)
{
    const eventdrag::Span shot{8.0, 2.0};
    EXPECT_DOUBLE_EQ(eventdrag::dragged(shot, true, Zone::body, 3.4, true, track).beat, 11.4);
    EXPECT_DOUBLE_EQ(eventdrag::dragged(shot, true, Zone::body, 3.4, true, track).bars, 2.0);
}

TEST(EventDrag, TheBodyStopsAtTheTracksStartAndEnd)
{
    const eventdrag::Span shot{8.0, 2.0}; // 8 beats long
    EXPECT_DOUBLE_EQ(eventdrag::dragged(shot, true, Zone::body, -20.0, false, track).beat, 0.0);
    EXPECT_DOUBLE_EQ(eventdrag::dragged(shot, true, Zone::body, 100.0, false, track).beat, 56.0) << "ends at the end";
    EXPECT_DOUBLE_EQ(eventdrag::dragged(shot, true, Zone::body, 100.0, true, track).beat, 56.0);
    const eventdrag::Span offBeat{8.5, 2.0};
    EXPECT_DOUBLE_EQ(eventdrag::dragged(offBeat, true, Zone::body, 100.0, false, track).beat, 55.5)
        << "the last whole beat that still fits";
    const eventdrag::Span position{60.0, 0.0};
    EXPECT_DOUBLE_EQ(eventdrag::dragged(position, false, Zone::body, 10.0, false, track).beat, 64.0)
        << "a position has no length: up to the end itself";
    const eventdrag::Span pastTheEnd{60.0, 2.0}; // a file's shot that already runs over the end
    EXPECT_EQ(eventdrag::dragged(pastTheEnd, true, Zone::body, 0.0, false, track), pastTheEnd)
        << "a press alone does not push it back";
    EXPECT_DOUBLE_EQ(eventdrag::dragged(pastTheEnd, true, Zone::body, 3.0, false, track).beat, 60.0) << "never further out";
}

TEST(EventDrag, TheEndEdgeStepsThroughTheLengthDetentsAndTheStartStays)
{
    const eventdrag::Span shot{8.0, 2.0}; // ends at 16
    EXPECT_EQ(eventdrag::dragged(shot, true, Zone::end, 9.0, false, track), (eventdrag::Span{8.0, 4.0}))
        << "17 beats long: 4 bars is nearer than 8";
    EXPECT_EQ(eventdrag::dragged(shot, true, Zone::end, -6.0, false, track), (eventdrag::Span{8.0, 0.5}));
    EXPECT_EQ(eventdrag::dragged(shot, true, Zone::end, -20.0, false, track), (eventdrag::Span{8.0, 0.25}))
        << "the shortest is the LENGTH tile's: 1/4 bar";
    EXPECT_EQ(eventdrag::dragged(shot, true, Zone::end, 1.0, false, track), shot);
    EXPECT_EQ(eventdrag::dragged(shot, true, Zone::end, 1.0, true, track), shot) << "a free drag has the same detents";
    EXPECT_EQ(eventdrag::dragged(shot, true, Zone::end, 100.0, false, track), (eventdrag::Span{8.0, 8.0}));
    const eventdrag::Span late{40.0, 2.0};
    EXPECT_EQ(eventdrag::dragged(late, true, Zone::end, 100.0, false, track), (eventdrag::Span{40.0, 4.0}))
        << "8 bars would run past the end: the longest that fits";
}

TEST(EventDrag, TheStartEdgeStepsThroughTheDetentsAndTheEndStays)
{
    const eventdrag::Span shot{16.0, 2.0}; // ends at 24
    EXPECT_EQ(eventdrag::dragged(shot, true, Zone::start, -9.0, false, track), (eventdrag::Span{8.0, 4.0}));
    EXPECT_EQ(eventdrag::dragged(shot, true, Zone::start, 6.0, false, track), (eventdrag::Span{22.0, 0.5}));
    EXPECT_EQ(eventdrag::dragged(shot, true, Zone::start, 1.0, false, track), shot);
    EXPECT_EQ(eventdrag::dragged(shot, true, Zone::start, -100.0, false, track), (eventdrag::Span{8.0, 4.0}))
        << "8 bars would start before the first beat: the longest that fits";
}

TEST(EventDrag, OnlyAShotHasEdges)
{
    const eventdrag::Span position{8.0, 0.0};
    EXPECT_EQ(eventdrag::dragged(position, false, Zone::end, 5.0, false, track), position);
    EXPECT_EQ(eventdrag::dragged(position, false, Zone::start, 5.0, false, track), position);
    EXPECT_EQ(eventdrag::dragged(position, false, Zone::none, 5.0, false, track), position);
}

TEST(EventDrag, TheStatusLineSaysWhatChanged)
{
    EXPECT_EQ(eventdrag::doneText(Zone::body, {45.0, 2.0}, 4), "Moved to bar 12.2");
    EXPECT_EQ(eventdrag::doneText(Zone::end, {44.0, 2.0}, 4), "Length 2 bars, ends bar 14.1");
    EXPECT_EQ(eventdrag::doneText(Zone::start, {45.0, 0.25}, 4), "Starts bar 12.2, length 1/4 bar");
}

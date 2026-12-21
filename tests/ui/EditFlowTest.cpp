// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
// The workflow row's texts and steps (mockup tunes-edit-workflow, 2026-12-17): NEXT and PREV walk the events in their
// order, "event 3 of 7", where an event ends (LENGTH's foot, LISTEN EVENT's loop) and where DUPLICATE puts its copy.
#include "ui/EditFlow.h"

#include <gtest/gtest.h>

#include <optional>

TEST(EditFlow, NextAndPrevWalkTheEventsAndStopAtTheEnds)
{
    EXPECT_EQ(editflow::step(-1, 3, true), 0) << "nothing selected: NEXT takes the first";
    EXPECT_EQ(editflow::step(-1, 3, false), 2) << "PREV the last";
    EXPECT_EQ(editflow::step(0, 3, true), 1);
    EXPECT_EQ(editflow::step(2, 3, true), 2) << "the last stays";
    EXPECT_EQ(editflow::step(0, 3, false), 0) << "the first stays";
    EXPECT_EQ(editflow::step(-1, 0, true), -1) << "no events: none";
}

TEST(EditFlow, CountAndBarTexts)
{
    EXPECT_EQ(editflow::countText(2, 7), "event 3 of 7");
    EXPECT_EQ(editflow::countText(-1, 7), "7 events");
    EXPECT_EQ(editflow::countText(-1, 0), "no events");
    EXPECT_EQ(editflow::barText(133.0, 4), "bar 34.2");
    EXPECT_EQ(editflow::barText(132.0, 4), "bar 34.1");
}

TEST(EditFlow, AnEventEndsAfterItsLengthOrItsPath)
{
    a3t::Event shot;
    shot.type = a3t::EventType::shot;
    shot.beat = 8.0;
    shot.bars = 2.0;
    EXPECT_DOUBLE_EQ(editflow::endBeat(shot, 4), 16.0) << "a shot: its bars";

    a3t::Event pos;
    pos.type = a3t::EventType::setpos;
    pos.beat = 8.0;
    EXPECT_DOUBLE_EQ(editflow::endBeat(pos, 4), 12.0) << "no path: one bar";
    pos.path.push_back({6.0, 10.0, 0.0});
    EXPECT_DOUBLE_EQ(editflow::endBeat(pos, 4), 14.0) << "a path: its last point";

    a3t::Event width;
    width.type = a3t::EventType::setwidth;
    width.beat = 8.0;
    width.widthPath.push_back({3.0, 90.0});
    EXPECT_DOUBLE_EQ(editflow::endBeat(width, 4), 11.0);
}

TEST(EditFlow, ADuplicateLandsWhereTheOriginalEnds)
{
    a3t::Event shot;
    shot.type = a3t::EventType::shot;
    shot.stem = 2;
    shot.beat = 8.0;
    shot.bars = 2.0;
    shot.seed = 7;
    const auto copy = editflow::duplicateOf(shot, 4);
    EXPECT_DOUBLE_EQ(copy.beat, 16.0);
    EXPECT_EQ(copy.stem, 2);
    EXPECT_EQ(copy.seed, 7u) << "the same pattern";
    EXPECT_EQ(copy.origin, a3t::Origin::hand);
}

// A copy is nobody's favourite yet: the thumbs-up stays with the original.
TEST(EditFlow, ADuplicateOfAThumbedEventIsNotRated)
{
    a3t::Event shot;
    shot.type = a3t::EventType::shot;
    shot.bars = 2.0;
    shot.good = true;
    EXPECT_FALSE(editflow::duplicateOf(shot, 4).good);
}

// LISTEN EVENT's loop (maintainer, 2026-12-18): from the bar line at or before the event, whole bars (4 beats in 4/4),
// at least one, as many as hold the whole event; at the track's end the whole bars that still fit.
namespace
{
void expectLoop(std::optional<editflow::BeatSpan> loop, double start, double end, const char* what)
{
    ASSERT_TRUE(loop.has_value()) << what;
    EXPECT_DOUBLE_EQ(loop->start, start) << what;
    EXPECT_DOUBLE_EQ(loop->end, end) << what;
}
} // namespace

TEST(EditFlow, TheListenLoopStartsOnTheBarLineAndRunsWholeBars)
{
    const double from = 0.0, to = 400.0;
    expectLoop(editflow::listenLoop(5.0, 7.0, from, to, 4), 4.0, 8.0, "inside one bar, mid-bar: that bar");
    expectLoop(editflow::listenLoop(6.0, 10.0, from, to, 4), 4.0, 12.0, "over a bar line: both bars");
    expectLoop(editflow::listenLoop(8.0, 12.0, from, to, 4), 8.0, 12.0, "4 beats on a downbeat: as it is");
    expectLoop(editflow::listenLoop(8.0, 13.0, from, to, 4), 8.0, 16.0, "5 beats: 8");
    expectLoop(editflow::listenLoop(8.0, 17.0, from, to, 4), 8.0, 20.0, "9 beats: 12");
    expectLoop(editflow::listenLoop(5.5, 6.0, from, to, 4), 4.0, 8.0, "shorter than a beat: one bar");
    expectLoop(editflow::listenLoop(9.0, 9.0, from, to, 4), 8.0, 12.0, "no length at all: one bar");
    expectLoop(editflow::listenLoop(8.0 - 1e-9, 12.0 + 1e-9, from, to, 4), 8.0, 12.0, "a rounding hair is no bar");
}

TEST(EditFlow, TheListenLoopKeepsToTheTrack)
{
    expectLoop(editflow::listenLoop(16.0, 23.0, 0.0, 22.0, 4), 16.0, 20.0, "past the end: the whole bars that fit");
    expectLoop(editflow::listenLoop(20.5, 23.0, 0.0, 22.5, 4), 20.0, 22.5,
               "not one whole bar left: to the end, never before the event");
    EXPECT_FALSE(editflow::listenLoop(23.0, 24.0, 0.0, 22.5, 4).has_value()) << "after the track: nothing to loop";
    // The grid's first beat at 0.5 s and 120 bpm: the track starts at beat -1, before the first bar line.
    expectLoop(editflow::listenLoop(0.0, 3.0, -1.0, 400.0, 4), 0.0, 4.0, "the first beat is a downbeat");
    expectLoop(editflow::listenLoop(-0.5, 1.0, -1.0, 400.0, 4), -1.0, 3.0, "before the first bar: from the track's start");
}

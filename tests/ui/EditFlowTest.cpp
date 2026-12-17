// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
// The workflow row's texts and steps (mockup tunes-edit-workflow, 2026-12-17): NEXT and PREV walk the events in their
// order, "event 3 of 7", where an event ends (LENGTH's foot, LISTEN EVENT's loop) and where DUPLICATE puts its copy.
#include "ui/EditFlow.h"

#include <gtest/gtest.h>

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

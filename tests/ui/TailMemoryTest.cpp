// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "ui/TailMemory.h"

#include <gtest/gtest.h>

namespace
{
constexpr double frame = 1.0 / 30.0;

// A stem that goes round at 90 degrees a second, looked at 30 times a second.
void turn(tail::Memory& memory, double from, double until)
{
    for (double t = from; t <= until + 1.0e-9; t += frame)
        memory.take({{(float)(90.0 * t), 20.0f, 60.0f}}, t);
}
} // namespace

TEST(TailMemory, AMovingStemHasATailFromOldToNow)
{
    tail::Memory memory;
    turn(memory, 0.0, 1.0);
    const auto tails = memory.tails(1.0);
    ASSERT_EQ(tails.size(), 1u);
    ASSERT_GT(tails[0].size(), 20u);
    EXPECT_NEAR(tails[0].back().azimuth, 90.0, 3.1);
    EXPECT_NEAR(tails[0].back().age, 0.0f, 0.03f);
    EXPECT_NEAR(tails[0].front().azimuth, 0.0, 0.01);
    for (size_t i = 1; i < tails[0].size(); ++i)
        EXPECT_LT(tails[0][i].age, tails[0][i - 1].age);
}

TEST(TailMemory, ATailIsNoLongerThanItsSeconds)
{
    tail::Memory memory;
    turn(memory, 0.0, 1.9);
    const auto tails = memory.tails(1.9);
    ASSERT_EQ(tails.size(), 1u);
    ASSERT_FALSE(tails[0].empty());
    EXPECT_LE(tails[0].front().age, 1.0f);
    EXPECT_NEAR(tails[0].front().azimuth, 90.0 * (1.9 - tail::seconds), 3.1);
}

TEST(TailMemory, AStillStemHasNoTail)
{
    tail::Memory memory;
    for (double t = 0.0; t < 1.0; t += frame)
        memory.take({{30.0f, 10.0f, 60.0f}}, t);
    const auto tails = memory.tails(1.0);
    ASSERT_EQ(tails.size(), 1u);
    EXPECT_TRUE(tails[0].empty());
}

TEST(TailMemory, AStemThatStopsLosesItsTail)
{
    tail::Memory memory;
    turn(memory, 0.0, 1.0);
    for (double t = 1.0 + frame; t < 1.7; t += frame)
        memory.take({{90.0f, 20.0f, 60.0f}}, t);
    const auto half = memory.tails(1.7);
    ASSERT_EQ(half.size(), 1u);
    ASSERT_FALSE(half[0].empty()) << "it runs out, it does not vanish";
    EXPECT_GT(half[0].front().azimuth, 25.0);
    for (double t = 1.7; t < 2.6; t += frame)
        memory.take({{90.0f, 20.0f, 60.0f}}, t);
    EXPECT_TRUE(memory.tails(2.6)[0].empty());
}

TEST(TailMemory, AStemThatCutsToAnotherPlaceStartsANewTail)
{
    tail::Memory memory;
    turn(memory, 0.0, 0.5);
    memory.take({{-120.0f, 0.0f, 60.0f}}, 0.5 + frame);
    EXPECT_TRUE(memory.tails(0.5 + frame)[0].empty()) << "no line across the dome";
}

// Straight up every azimuth is the same place: passing it is a path, however the numbers jump.
TEST(TailMemory, PassingStraightUpIsNoCut)
{
    tail::Memory memory;
    memory.take({{0.0f, 80.0f, 60.0f}}, 0.0);
    memory.take({{0.0f, 89.0f, 60.0f}}, frame);
    memory.take({{180.0f, 85.0f, 60.0f}}, 2.0 * frame);
    EXPECT_EQ(memory.tails(2.0 * frame)[0].size(), 3u);
}

TEST(TailMemory, AWidthAloneIsNoMovement)
{
    tail::Memory memory;
    memory.take({{30.0f, 10.0f, 60.0f}}, 0.0);
    memory.take({{30.0f, 10.0f, 90.0f}}, frame);
    EXPECT_TRUE(memory.tails(frame)[0].empty());
}

TEST(TailMemory, ClearForgetsAndAnotherStemCountStartsOver)
{
    tail::Memory memory;
    turn(memory, 0.0, 0.5);
    memory.clear();
    EXPECT_TRUE(memory.tails(0.5).empty());
    turn(memory, 0.0, 0.5);
    memory.take({{0.0f, 0.0f, 60.0f}, {90.0f, 0.0f, 60.0f}}, 0.6);
    const auto tails = memory.tails(0.6);
    ASSERT_EQ(tails.size(), 2u);
    EXPECT_TRUE(tails[0].empty());
}

TEST(TailMemory, APlayheadJumpsWhenItDoesNotPlayThere)
{
    EXPECT_FALSE(tail::playheadJumped(10.0, 10.033, frame));
    EXPECT_FALSE(tail::playheadJumped(10.0, 10.0, frame)) << "stopped";
    EXPECT_FALSE(tail::playheadJumped(10.0, 10.05, frame)) << "fast";
    EXPECT_FALSE(tail::playheadJumped(10.0, 11.0, 1.0)) << "a late timer";
    EXPECT_TRUE(tail::playheadJumped(10.0, 9.9, frame)) << "a loop's way back";
    EXPECT_TRUE(tail::playheadJumped(10.0, 42.0, frame)) << "a hot cue";
}

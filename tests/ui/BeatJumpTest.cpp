// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "ui/BeatJump.h"
#include "ui/BeatLoop.h"

#include <gtest/gtest.h>

#include <cmath>

namespace
{
constexpr auto back = beatjump::Direction::back, forward = beatjump::Direction::forward;

double phaseAt(double seconds, double bpm, double firstBeat)
{
    const auto beats = (seconds - firstBeat) * bpm / 60.0;
    return beats - std::floor(beats);
}
} // namespace

TEST(BeatJump, MovesByWholeBeatsAndKeepsThePhase)
{
    constexpr double bpm = 121.7, firstBeat = 0.31, position = 61.234;
    for (const auto beats : beatjump::sizes)
        for (const auto direction : {back, forward})
        {
            const auto shift = beatjump::shiftSeconds({position, 300.0, bpm, {}}, direction, beats);
            ASSERT_TRUE(shift.has_value()) << beats;
            EXPECT_NEAR(*shift * bpm / 60.0, (int)direction * beats, 1e-9);
            EXPECT_NEAR(phaseAt(position + *shift, bpm, firstBeat), phaseAt(position, bpm, firstBeat), 1e-9) << beats;
        }
}

TEST(BeatJump, RefusesOutsideTheTrack)
{
    const auto at = [](double position) { return beatjump::Place{position, 60.0, 120.0, {}}; }; // 16 beats: 8 s
    EXPECT_FALSE(beatjump::shiftSeconds(at(7.9), back, 16).has_value());
    EXPECT_TRUE(beatjump::shiftSeconds(at(8.0), back, 16).has_value()) << "exactly onto the start";
    EXPECT_FALSE(beatjump::shiftSeconds(at(52.0), forward, 16).has_value()) << "the end itself is not in the track";
    EXPECT_TRUE(beatjump::shiftSeconds(at(51.9), forward, 16).has_value());
    EXPECT_FALSE(beatjump::shiftSeconds({0.0, 0.0, 120.0, {}}, forward, 1).has_value()) << "no track";
}

TEST(BeatJump, RefusesWithoutAGrid)
{
    EXPECT_FALSE(beatjump::shiftSeconds({30.0, 60.0, 0.0, {}}, forward, 4).has_value());
}

// The loop goes along, so it has to fit as well.
TEST(BeatJump, RefusesWhereTheRunningLoopWouldLeaveTheTrack)
{
    const auto looping = [](double in, double position, double out) {
        return beatjump::Place{position, 60.0, 120.0, beatjump::Place::Loop{in, out}};
    };
    EXPECT_FALSE(beatjump::shiftSeconds(looping(7.0, 9.0, 11.0), back, 16).has_value());
    EXPECT_TRUE(beatjump::shiftSeconds(looping(8.0, 9.0, 11.0), back, 16).has_value());
    EXPECT_FALSE(beatjump::shiftSeconds(looping(49.0, 50.0, 53.0), forward, 16).has_value());
    EXPECT_TRUE(beatjump::shiftSeconds(looping(48.0, 50.0, 52.0), forward, 16).has_value()) << "the loop may end with the track";
}

TEST(BeatJump, TheSizesStepFrom1To32AndStartAgain)
{
    int beats = 1;
    for (const auto expected : {2, 4, 8, 16, 32, 1})
    {
        beats = beatjump::nextSize(beats);
        EXPECT_EQ(beats, expected);
    }
    EXPECT_TRUE(beatjump::isSize(beatjump::defaultBeats));
    EXPECT_FALSE(beatjump::isSize(3));
}

TEST(BeatLoop, TheSizeStepsFrom1To16)
{
    EXPECT_EQ(beatloop::defaultBeats, 4);
    int beats = 4;
    for (const auto expected : {8, 16, 1, 2, 4})
        EXPECT_EQ(beats = beatloop::nextSize(beats), expected);
    EXPECT_TRUE(beatloop::isSize(16));
    EXPECT_FALSE(beatloop::isSize(32));
    EXPECT_FALSE(beatloop::isSize(3));
}

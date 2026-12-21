// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
// DUPLICATE INVERTED (maintainer, 2026-12-18: "3d event duplicate inverted um ohne sprung zurücklaufen zu lassen"): a
// copy of the selected shot where it ends that runs its movement back, so the stem goes on from where the original
// ended and comes back to where it began. The motion is sampled with the deck's own engine (motionlite::shapePose).
#include "ui/InvertedCopy.h"

#include <A3tAdapter.h>
#include <EventDocument.h>
#include <MotionLite.h>

#include <gtest/gtest.h>

#include <cmath>
#include <optional>
#include <string>
#include <vector>

namespace
{
constexpr int perBar = 4;
constexpr double tolerance = 1e-3; // degrees
constexpr double justBefore = 1e-6; // beats

a3t::Event shotAt(double beat, a3t::Shape shape, double bars = 2.0)
{
    a3t::Event shot;
    shot.type = a3t::EventType::shot;
    shot.stem = 1;
    shot.beat = beat;
    shot.shape = shape;
    shot.bars = bars;
    shot.seed = 0x5eed;
    return shot;
}

a3t::Event positionAt(double beat, double azimuth, double elevation)
{
    a3t::Event position;
    position.type = a3t::EventType::setpos;
    position.stem = 1;
    position.beat = beat;
    position.azimuth = azimuth;
    position.elevation = elevation;
    return position;
}

double arc(double a, double b)
{
    return std::abs(std::remainder(a - b, 360.0));
}

// The pose the deck plays for `shot` at `t` beats into it: its home is the stem's pose at that beat (DeckMotion's
// applyHomes), the movement MotionLite's.
spatial::Pose played(const std::vector<a3t::Event>& events, const a3t::Event& shot, double t)
{
    const auto home = a3t::poseAt(events, shot.stem, shot.beat + t, {});
    motionlite::ElevationMod elev;
    if (shot.elevBase)
        elev.base = (float)*shot.elevBase;
    if (shot.elevDepth)
        elev.depth = (float)*shot.elevDepth;
    elev.rate = shot.elevRate;
    elev.invert = shot.elevInvert;
    return motionlite::shapePose(a3tadapter::shapeOf(shot.shape),
                                 {(float)home.azimuth, (float)home.elevation, (float)home.width}, t,
                                 motionlite::shotLengthBeats(shot.bars), shot.seed, shot.reversed, shot.speed, elev);
}

const a3t::Event& shotOn(const EventDocument& document, double beat)
{
    const auto at = document.indexAt(1, beat, a3t::EventType::shot);
    EXPECT_GE(at, 0) << "a shot at " << beat;
    return document.events()[(size_t)std::max(at, 0)];
}

// The shots here are 2 bars long: a lap in them is two bars, a wave across them unset.
using N = a3t::NoteValue;

std::string textOf(std::optional<N> value)
{
    return value ? a3t::noteValueText(*value) : "shot";
}

struct Case
{
    a3t::Shape shape;
    N speed = N::twoBars;
    bool reversed = false;
    std::optional<double> base, depth;
    std::optional<N> rate;
    bool invert = false;
    bool withStart = true; // a start position at the original's beat

    std::string name() const
    {
        return "shape " + std::to_string((int)shape) + " speed " + textOf(speed) + (reversed ? " reversed" : "")
               + " base " + (base ? std::to_string(*base) : "-") + " depth " + (depth ? std::to_string(*depth) : "-")
               + " rate " + textOf(rate) + (invert ? " inverted" : "") + (withStart ? " start" : " lane");
    }
};

std::vector<Case> continuousCases()
{
    std::vector<Case> out;
    for (const auto speed : {N::eightBars, N::fourBars, N::twoBars, N::oneBar, N::half, N::quarterTriplet, N::halfDotted})
        for (const auto reversed : {false, true})
            out.push_back({a3t::Shape::orbit, speed, reversed});
    for (const auto rate : std::vector<std::optional<N>>{N::eightBars, N::fourBars, std::nullopt, N::oneBar, N::half, N::quarterDotted})
        for (const auto invert : {false, true})
        {
            out.push_back({a3t::Shape::orbit, N::fourBars, false, 20.0, 30.0, rate, invert});
            out.push_back({a3t::Shape::orbit, N::twoBars, true, std::nullopt, 25.0, rate, invert});
            out.push_back({a3t::Shape::rise, N::twoBars, false, std::nullopt, std::nullopt, rate, invert});
            out.push_back({a3t::Shape::rise, N::twoBars, false, 10.0, 40.0, rate, invert});
            out.push_back({a3t::Shape::rise, N::twoBars, false, 15.0, 0.0, rate, invert}); // steady
        }
    out.push_back({a3t::Shape::orbit, N::eightBars, false, std::nullopt, std::nullopt, std::nullopt, false, false});
    out.push_back({a3t::Shape::rise, N::twoBars, false, std::nullopt, std::nullopt, N::fourBars, false, false});
    return out;
}

void apply(const Case& c, a3t::Event& shot)
{
    shot.speed = c.speed;
    shot.reversed = c.reversed;
    shot.elevBase = c.base;
    shot.elevDepth = c.depth;
    shot.elevRate = c.rate;
    shot.elevInvert = c.invert;
}
} // namespace

// ORBIT and RISE (with every height wave): the copy's first sample is the original's last, its last the original's
// first, and after the copy the stem stands where it stood before the edit.
TEST(InvertedCopy, OrbitAndRiseRunBackWithoutAJumpAtTheSeam)
{
    for (const auto& c : continuousCases())
    {
        auto original = shotAt(8.0, c.shape);
        apply(c, original);
        std::vector<a3t::Event> events{original};
        if (c.withStart)
            events.insert(events.begin(), positionAt(8.0, 30.0, 10.0));
        EventDocument document(events);
        const auto before = a3t::poseAt(document.events(), 1, 16.0 + 8.0, {});

        const auto result = invertedcopy::insert(document, original, {}, perBar);
        ASSERT_TRUE(result.error.empty()) << result.error << " " << c.name();
        const auto& copy = shotOn(document, 16.0);
        const auto& now = document.events();
        const auto length = motionlite::shotLengthBeats(original.bars);

        const auto originalEnd = played(now, original, length - justBefore);
        const auto copyStart = played(now, copy, 0.0);
        EXPECT_LT(arc(originalEnd.azimuth, copyStart.azimuth), tolerance) << "seam azimuth, " << c.name();
        EXPECT_NEAR(originalEnd.elevation, copyStart.elevation, tolerance) << "seam elevation, " << c.name();

        const auto originalStart = played(now, original, 0.0);
        const auto copyEnd = played(now, copy, length - justBefore);
        EXPECT_LT(arc(originalStart.azimuth, copyEnd.azimuth), tolerance) << "back where it began, " << c.name();
        EXPECT_NEAR(originalStart.elevation, copyEnd.elevation, tolerance) << "back where it began, " << c.name();

        const auto after = a3t::poseAt(now, 1, 24.0, {});
        EXPECT_LT(arc(after.azimuth, before.azimuth), tolerance) << "after the copy, " << c.name();
        EXPECT_NEAR(after.elevation, before.elevation, tolerance) << "after the copy, " << c.name();
        // Where the copy ends no jump the original did not make where it began (a base off the home jumps there).
        const auto home = a3t::poseAt(now, 1, original.beat, {});
        EXPECT_LE(arc(after.azimuth, copyEnd.azimuth), arc(home.azimuth, originalStart.azimuth) + tolerance) << c.name();
        EXPECT_LE(std::abs(after.elevation - copyEnd.elevation),
                  std::abs(home.elevation - originalStart.elevation) + tolerance)
            << "no new jump where the copy ends, " << c.name();
    }
}

// ORBIT runs the same circle back: every sample of the copy is the original's mirrored in time.
TEST(InvertedCopy, OrbitIsTheOriginalMirroredInTime)
{
    for (const auto speed : {N::eightBars, N::fourBars, N::twoBars, N::half, N::halfDotted, N::halfTriplet})
    {
        auto original = shotAt(8.0, a3t::Shape::orbit);
        original.speed = speed;
        original.elevDepth = 30.0;
        original.elevRate = N::fourBars;
        EventDocument document({positionAt(8.0, -40.0, 5.0), original});
        ASSERT_TRUE(invertedcopy::insert(document, original, {}, perBar).error.empty());
        const auto& copy = shotOn(document, 16.0);
        const auto length = motionlite::shotLengthBeats(original.bars);
        for (double t = 0.5; t < length; t += 0.5)
        {
            const auto forth = played(document.events(), original, length - t);
            const auto back = played(document.events(), copy, t);
            EXPECT_LT(arc(forth.azimuth, back.azimuth), tolerance) << "speed " << textOf(speed) << " t " << t;
            EXPECT_NEAR(forth.elevation, back.elevation, tolerance) << "speed " << textOf(speed) << " t " << t;
        }
    }
}

// CROSS and SCAT are hops: each starts on its first hit, and where a hit would start in its last beat (a quarter and
// faster) that beat goes home. The copy's home is where the original ended, its own last beat lands where the original
// started, and the stem stands after it where it stood before. CROSS runs its jumps backwards (reversed); SCAT cannot
// (its hits are drawn from the seed in order), so it repeats its hits.
TEST(InvertedCopy, CrossAndScatRestWhereTheOriginalEnded)
{
    for (const auto shape : {a3t::Shape::ping, a3t::Shape::scat})
        for (const auto rate : std::vector<std::optional<N>>{N::fourBars, std::nullopt})
        {
            auto original = shotAt(8.0, shape);
            original.speed = N::quarter;
            original.reversed = false;
            original.elevDepth = 20.0;
            original.elevRate = rate;
            EventDocument document({positionAt(8.0, 30.0, 10.0), original});
            const auto before = a3t::poseAt(document.events(), 1, 24.0, {});
            ASSERT_TRUE(invertedcopy::insert(document, original, {}, perBar).error.empty());
            const auto& copy = shotOn(document, 16.0);
            const auto& now = document.events();
            const auto length = motionlite::shotLengthBeats(original.bars);
            EXPECT_EQ(copy.reversed, shape == a3t::Shape::ping) << (int)shape;
            EXPECT_EQ(copy.seed, original.seed);

            const auto originalEnd = played(now, original, length - justBefore);
            const auto copyHome = a3t::poseAt(now, 1, 16.0, {});
            EXPECT_LT(arc(originalEnd.azimuth, copyHome.azimuth), tolerance) << (int)shape << " rate " << textOf(rate);
            EXPECT_NEAR(originalEnd.elevation, copyHome.elevation, tolerance) << (int)shape << " rate " << textOf(rate);
            const auto copyLast = played(now, copy, length - justBefore);
            const auto originalBefore = a3t::poseAt(now, 1, original.beat, {}); // the stem before the first hit
            EXPECT_LT(arc(copyLast.azimuth, originalBefore.azimuth), tolerance) << (int)shape << " rate " << textOf(rate);
            EXPECT_NEAR(copyLast.elevation, originalBefore.elevation, tolerance) << (int)shape << " rate " << textOf(rate);
            const auto after = a3t::poseAt(now, 1, 24.0, {});
            EXPECT_LT(arc(after.azimuth, before.azimuth), tolerance);
            EXPECT_NEAR(after.elevation, before.elevation, tolerance);
        }
}

// At a half and slower a hit held into the last beat holds to the end (a3-analysis MotionLite, 2026-12-21): the
// original ends on its last hit, the copy starts its home there and holds its own last hit; after both the stem stands
// where it stood before.
TEST(InvertedCopy, SlowHopsHoldTheirLastHitToTheEnd)
{
    for (const auto shape : {a3t::Shape::ping, a3t::Shape::scat})
    {
        auto original = shotAt(8.0, shape);
        original.speed = N::oneBar;
        original.reversed = false;
        EventDocument document({positionAt(8.0, 30.0, 10.0), original});
        const auto before = a3t::poseAt(document.events(), 1, 24.0, {});
        ASSERT_TRUE(invertedcopy::insert(document, original, {}, perBar).error.empty());
        const auto& copy = shotOn(document, 16.0);
        const auto& now = document.events();
        const auto length = motionlite::shotLengthBeats(original.bars);
        const auto originalEnd = played(now, original, length - justBefore);
        const auto originalHeld = played(now, original, length - 1.0 - justBefore);
        EXPECT_LT(arc(originalEnd.azimuth, originalHeld.azimuth), tolerance) << (int)shape;
        const auto copyHome = a3t::poseAt(now, 1, 16.0, {});
        EXPECT_LT(arc(originalEnd.azimuth, copyHome.azimuth), tolerance) << (int)shape;
        const auto copyEnd = played(now, copy, length - justBefore);
        const auto copyHeld = played(now, copy, length - 1.0 - justBefore);
        EXPECT_LT(arc(copyEnd.azimuth, copyHeld.azimuth), tolerance) << (int)shape;
        const auto after = a3t::poseAt(now, 1, 24.0, {});
        EXPECT_LT(arc(after.azimuth, before.azimuth), tolerance);
    }
}

// The copy keeps what DUPLICATE keeps (stem, shape, length, tempo, seed) and is a hand event; its start position
// holds the original's end, which tile 2 reads (a3t::poseAt at the copy's beat).
TEST(InvertedCopy, TheCopysStartPositionIsWhereTheOriginalEnded)
{
    auto original = shotAt(8.0, a3t::Shape::orbit);
    original.speed = N::fourBars; // half a lap in the 2-bar shot
    original.origin = a3t::Origin::prepared;
    EventDocument document({positionAt(8.0, 30.0, 10.0), original});
    const auto result = invertedcopy::insert(document, original, {}, perBar);
    ASSERT_TRUE(result.error.empty());
    EXPECT_DOUBLE_EQ(result.copy.beat, 16.0);
    const auto& copy = shotOn(document, 16.0);
    EXPECT_EQ(copy.origin, a3t::Origin::hand);
    EXPECT_EQ(copy.stem, 1);
    EXPECT_DOUBLE_EQ(copy.bars, 2.0);
    EXPECT_EQ(copy.speed, N::fourBars);
    EXPECT_TRUE(copy.reversed);
    const auto start = document.indexAt(1, 16.0, a3t::EventType::setpos);
    ASSERT_GE(start, 0);
    EXPECT_NEAR(document.events()[(size_t)start].azimuth, -150.0, tolerance) << "half a lap on from 30";
    EXPECT_NEAR(document.events()[(size_t)start].elevation, 10.0, tolerance);
    const auto restore = document.indexAt(1, 24.0, a3t::EventType::setpos);
    ASSERT_GE(restore, 0) << "where the copy ends the stem stands where it stood";
    EXPECT_NEAR(document.events()[(size_t)restore].azimuth, 30.0, tolerance);
}

// Where nothing moves the stem's home (a whole lap, no height wave) the copy needs no position of its own.
TEST(InvertedCopy, AWholeLapNeedsNoPosition)
{
    auto original = shotAt(8.0, a3t::Shape::orbit);
    EventDocument document({original});
    ASSERT_TRUE(invertedcopy::insert(document, original, {}, perBar).error.empty());
    EXPECT_EQ(document.events().size(), 2u);
    EXPECT_TRUE(shotOn(document, 16.0).reversed);
}

// Without a position before it, the stem stood on its default: where the copy ends a position reset puts it back.
TEST(InvertedCopy, OnTheStemsDefaultTheCopyEndsWithAReset)
{
    auto original = shotAt(8.0, a3t::Shape::orbit);
    original.speed = N::eightBars;
    EventDocument document({original});
    ASSERT_TRUE(invertedcopy::insert(document, original, {}, perBar).error.empty());
    const auto end = document.indexAt(1, 24.0, a3t::EventType::resetpos);
    ASSERT_GE(end, 0);
    EXPECT_EQ(document.events()[(size_t)end].type, a3t::EventType::resetpos);
}

// A position already where the copy ends is the next event's start: it stays as it is.
TEST(InvertedCopy, APositionWhereTheCopyEndsStays)
{
    auto original = shotAt(8.0, a3t::Shape::orbit);
    original.speed = N::fourBars;
    const auto next = positionAt(24.0, 77.0, 33.0);
    EventDocument document({positionAt(8.0, 30.0, 10.0), original, next});
    ASSERT_TRUE(invertedcopy::insert(document, original, {}, perBar).error.empty());
    const auto at = document.indexAt(1, 24.0, a3t::EventType::setpos);
    ASSERT_GE(at, 0);
    EXPECT_EQ(document.events()[(size_t)at], next);
}

// A shot already where the original ends: refused as DUPLICATE is, nothing changed.
TEST(InvertedCopy, AnOccupiedSlotIsRefusedAndChangesNothing)
{
    auto original = shotAt(8.0, a3t::Shape::orbit);
    original.speed = N::fourBars;
    const std::vector<a3t::Event> events{positionAt(8.0, 30.0, 10.0), original, shotAt(16.0, a3t::Shape::rise)};
    EventDocument document(events);
    const auto result = invertedcopy::insert(document, original, {}, perBar);
    EXPECT_FALSE(result.error.empty());
    EXPECT_EQ(document.events(), events);
}

// The copy, its start position and the position after it: one undo step (the caller's group).
TEST(InvertedCopy, OneUndoStepInTheCallersGroup)
{
    auto original = shotAt(8.0, a3t::Shape::orbit);
    original.speed = N::fourBars;
    const std::vector<a3t::Event> events{positionAt(8.0, 30.0, 10.0), original};
    EventDocument document(events);
    document.beginGroup();
    ASSERT_TRUE(invertedcopy::insert(document, original, {}, perBar).error.empty());
    document.endGroup();
    EXPECT_EQ(document.events().size(), 5u);
    ASSERT_TRUE(document.undo());
    EXPECT_EQ(document.events(), events);
    EXPECT_FALSE(document.canUndo());
}

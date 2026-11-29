// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "ui/EventDocument.h"
#include "ui/PathRecorder.h"

#include <gtest/gtest.h>

#include <cmath>

namespace
{
a3t::Event setpos(int stem, double beat, std::vector<a3t::PathPoint> path = {})
{
    a3t::Event e;
    e.type = a3t::EventType::setpos;
    e.stem = stem;
    e.beat = beat;
    e.path = std::move(path);
    return e;
}

a3t::Event setwidth(int stem, double beat, std::vector<a3t::WidthPoint> path = {})
{
    a3t::Event e;
    e.type = a3t::EventType::setwidth;
    e.stem = stem;
    e.beat = beat;
    e.width = 60.0;
    e.widthPath = std::move(path);
    return e;
}

double wrappedDelta(double a, double b)
{
    auto d = std::fmod(b - a, 360.0);
    if (d > 180.0)
        d -= 360.0;
    if (d < -180.0)
        d += 360.0;
    return d;
}
} // namespace

TEST(PathRecorder, RecordsRelativeStrictlyIncreasingOffsets)
{
    EventDocument doc({setpos(0, 8.0)});
    PathRecorder rec(doc);
    ASSERT_TRUE(rec.begin(0, 8.0));
    for (int i = 1; i <= 8; ++i)
        EXPECT_TRUE(rec.add(8.0 + 0.5 * i, 10.0 * i, 5.0));
    // The same beat again, and a beat before the last one, are no new points.
    rec.add(12.0, 99.0, 5.0);
    rec.add(11.0, 99.0, 5.0);
    rec.end();

    const auto& path = doc.events()[0].path;
    ASSERT_EQ(path.size(), 8u);
    EXPECT_DOUBLE_EQ(path.front().beatOffset, 0.5);
    EXPECT_DOUBLE_EQ(path.back().beatOffset, 4.0);
    for (size_t i = 1; i < path.size(); ++i)
        EXPECT_GT(path[i].beatOffset, path[i - 1].beatOffset);
    EXPECT_DOUBLE_EQ(path[2].azimuth, 30.0);
}

TEST(PathRecorder, OverwriteDropsOldTail)
{
    EventDocument doc({setpos(0, 0.0, {{1.0, 10.0, 0.0}, {2.0, 20.0, 0.0}, {3.0, 30.0, 0.0}, {4.0, 40.0, 0.0},
                                       {5.0, 50.0, 0.0}})});
    PathRecorder rec(doc);
    ASSERT_TRUE(rec.begin(0, 2.5));
    EXPECT_TRUE(rec.add(2.6, -60.0, 0.0));
    EXPECT_TRUE(rec.add(3.0, -70.0, 0.0));
    rec.end();

    const auto& path = doc.events()[0].path;
    ASSERT_EQ(path.size(), 4u);
    EXPECT_EQ(path[0], (a3t::PathPoint{1.0, 10.0, 0.0}));
    EXPECT_EQ(path[1], (a3t::PathPoint{2.0, 20.0, 0.0}));
    EXPECT_EQ(path[2], (a3t::PathPoint{2.6, -60.0, 0.0}));
    EXPECT_EQ(path[3], (a3t::PathPoint{3.0, -70.0, 0.0}));
}

TEST(PathRecorder, ABeginWithoutPointsKeepsThePath)
{
    const std::vector<a3t::PathPoint> old{{1.0, 10.0, 0.0}, {2.0, 20.0, 0.0}};
    EventDocument doc({setpos(0, 0.0, old)});
    PathRecorder rec(doc);
    ASSERT_TRUE(rec.begin(0, 0.5));
    rec.end();
    EXPECT_EQ(doc.events()[0].path, old);
    EXPECT_FALSE(doc.canUndo());
}

TEST(PathRecorder, ThinsDenseInput)
{
    EventDocument doc({setpos(0, 0.0)});
    PathRecorder rec(doc);
    ASSERT_TRUE(rec.begin(0, 0.0));
    // 1000 samples in one beat, moving 0.01 degrees each: 10 degrees in all.
    for (int i = 1; i <= 1000; ++i)
        rec.add(i / 1000.0, i * 0.01, 0.0);
    rec.end();
    const auto& path = doc.events()[0].path;
    EXPECT_GE(path.size(), 2u);
    EXPECT_LE(path.size(), 16u);
    for (size_t i = 1; i < path.size(); ++i)
        EXPECT_GE(path[i].beatOffset - path[i - 1].beatOffset, PathRecorder::minBeatStep - 1e-9);
}

TEST(PathRecorder, AHeldPositionStaysHeldUntilTheMoveStarts)
{
    EventDocument doc({setpos(0, 0.0)});
    PathRecorder rec(doc);
    ASSERT_TRUE(rec.begin(0, 0.0));
    rec.add(0.5, 30.0, 0.0);
    for (int i = 1; i <= 16; ++i) // held still for two beats
        rec.add(0.5 + i * 0.125, 30.0, 0.0);
    rec.add(2.75, 90.0, 0.0);
    rec.end();
    // Between the hold and the move the stem must not drift: poseAt at 2.0 still says 30.
    const auto pose = a3t::poseAt(doc.events(), 0, 2.4, {});
    EXPECT_NEAR(pose.azimuth, 30.0, 1e-6);
}

TEST(PathRecorder, StopsAtPointLimit)
{
    EventDocument doc({setpos(0, 0.0)});
    PathRecorder rec(doc);
    ASSERT_TRUE(rec.begin(0, 0.0));
    bool stopped = false;
    for (int i = 1; i <= a3t::maxPathPoints + 10 && !stopped; ++i)
        stopped = !rec.add(i * 0.25, (i % 2) ? 10.0 : 20.0, 0.0);
    EXPECT_TRUE(stopped);
    EXPECT_FALSE(rec.add(1000.0, 50.0, 0.0)); // stays stopped
    EXPECT_TRUE(rec.problem().contains(juce::String(a3t::maxPathPoints)));
    rec.end();
    EXPECT_EQ((int)doc.events()[0].path.size(), a3t::maxPathPoints);
}

TEST(PathRecorder, StopsAtPathLength)
{
    EventDocument doc({setpos(0, 0.0)});
    PathRecorder rec(doc);
    ASSERT_TRUE(rec.begin(0, 4000.0));
    EXPECT_TRUE(rec.add(4090.0, 10.0, 0.0));
    EXPECT_FALSE(rec.add(4100.0, 20.0, 0.0));
    EXPECT_TRUE(rec.problem().contains("4096"));
    rec.end();
    EXPECT_EQ(doc.events()[0].path.size(), 1u);
}

TEST(PathRecorder, SeamKeepsShortestArc)
{
    EventDocument doc({setpos(0, 0.0)});
    PathRecorder rec(doc);
    ASSERT_TRUE(rec.begin(0, 0.0));
    // Over the back: 170, 175, 180, 185 (= -175), 190 (= -170), as an unwrapped drag gives them.
    for (int i = 0; i < 5; ++i)
        rec.add(0.5 + i * 0.5, 170.0 + 5.0 * i, 0.0);
    rec.end();
    const auto& path = doc.events()[0].path;
    ASSERT_EQ(path.size(), 5u);
    for (const auto& p : path)
        EXPECT_TRUE(p.azimuth >= -180.0 && p.azimuth <= 180.0) << p.azimuth;
    for (size_t i = 1; i < path.size(); ++i)
        EXPECT_LT(std::abs(wrappedDelta(path[i - 1].azimuth, path[i].azimuth)), 10.0);
    // Halfway between 175 and -175 the stem is behind, not in front.
    for (double beat = 1.0; beat <= 2.5; beat += 0.125)
        EXPECT_GT(std::abs(a3t::poseAt(doc.events(), 0, beat, {}).azimuth), 165.0) << beat;
}

TEST(PathRecorder, WholeGestureIsOneUndoStep)
{
    const std::vector<a3t::PathPoint> old{{1.0, 10.0, 0.0}, {3.0, 30.0, 0.0}};
    EventDocument doc({setpos(0, 0.0, old)});
    PathRecorder rec(doc);
    ASSERT_TRUE(rec.begin(0, 2.0));
    for (int i = 1; i <= 20; ++i)
        rec.add(2.0 + i * 0.25, 10.0 * i, 0.0);
    rec.end();
    EXPECT_NE(doc.events()[0].path, old);
    ASSERT_TRUE(doc.undo());
    EXPECT_EQ(doc.events()[0].path, old);
    EXPECT_FALSE(doc.canUndo());
}

TEST(PathRecorder, WidthPathRecordsLikePosition)
{
    EventDocument doc({setwidth(1, 4.0, {{1.0, 90.0}, {2.0, 120.0}, {3.0, 150.0}})});
    PathRecorder rec(doc);
    ASSERT_TRUE(rec.begin(0, 5.5));
    EXPECT_TRUE(rec.addWidth(6.0, 200.0));
    EXPECT_TRUE(rec.addWidth(6.5, 400.0)); // clamped to 360
    EXPECT_FALSE(rec.add(7.0, 10.0, 0.0)); // a width event takes no direction
    rec.end();
    const auto& path = doc.events()[0].widthPath;
    ASSERT_EQ(path.size(), 3u);
    EXPECT_EQ(path[0], (a3t::WidthPoint{1.0, 90.0}));
    EXPECT_EQ(path[1], (a3t::WidthPoint{2.0, 200.0}));
    EXPECT_EQ(path[2], (a3t::WidthPoint{2.5, 360.0}));
    EXPECT_TRUE(doc.events()[0].path.empty());
    ASSERT_TRUE(doc.undo());
    EXPECT_EQ(doc.events()[0].widthPath.size(), 3u);
}

TEST(PathRecorder, RefusesWhatItCannotRecordInto)
{
    a3t::Event shot;
    shot.beat = 4.0;
    EventDocument doc({shot, setpos(0, 8.0)});
    PathRecorder rec(doc);
    EXPECT_FALSE(rec.begin(0, 5.0));     // a shot has no path
    EXPECT_FALSE(rec.begin(1, 7.0));     // the playhead is before the event
    EXPECT_FALSE(rec.begin(5, 9.0));     // no such event
    EXPECT_FALSE(rec.problem().isEmpty());
    EXPECT_TRUE(rec.begin(1, 8.0));
    rec.end();
}

TEST(PathRecorder, SnapPutsPointsOnTheGrid)
{
    EventDocument doc({setpos(0, 1.0)});
    PathRecorder rec(doc);
    rec.setSnap(0.5); // 1/8: half a beat
    ASSERT_TRUE(rec.begin(0, 1.0));
    rec.add(1.1, 5.0, 0.0);  // snaps to 1.0: the event's own beat, no point
    rec.add(1.4, 10.0, 0.0); // 1.5
    rec.add(1.6, 12.0, 0.0); // 1.5 again: the newest value wins
    rec.add(2.2, 20.0, 0.0); // 2.0
    rec.add(2.3, 20.2, 0.0); // 2.5, kept although it barely moved
    rec.end();
    const auto& path = doc.events()[0].path;
    ASSERT_EQ(path.size(), 3u);
    EXPECT_EQ(path[0], (a3t::PathPoint{0.5, 12.0, 0.0}));
    EXPECT_EQ(path[1], (a3t::PathPoint{1.0, 20.0, 0.0}));
    EXPECT_EQ(path[2], (a3t::PathPoint{1.5, 20.2, 0.0}));
}

TEST(PathRecorder, SnapOffKeepsFreePositions)
{
    EventDocument doc({setpos(0, 1.0)});
    PathRecorder rec(doc);
    EXPECT_FALSE(rec.snap().has_value()); // default off
    rec.setSnap(0.25);
    rec.setSnap(std::nullopt);
    ASSERT_TRUE(rec.begin(0, 1.0));
    rec.add(1.37, 10.0, 0.0);
    rec.add(1.91, 20.0, 0.0);
    rec.end();
    const auto& path = doc.events()[0].path;
    ASSERT_EQ(path.size(), 2u);
    EXPECT_NEAR(path[0].beatOffset, 0.37, 1e-12);
    EXPECT_NEAR(path[1].beatOffset, 0.91, 1e-12);
}

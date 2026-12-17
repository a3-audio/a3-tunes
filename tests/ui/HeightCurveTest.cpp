// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
// The HEIGHT tile (mockup tunes-edit-workflow, 2026-12-17): the curve a shot's elevation follows, and each pot's value in
// force, the shape's own while the user set none (the pot then dimmed).
#include "ui/HeightCurve.h"

#include <gtest/gtest.h>

#include <algorithm>

namespace
{
a3t::Event shotOf(a3t::Shape shape)
{
    a3t::Event e;
    e.type = a3t::EventType::shot;
    e.shape = shape;
    e.bars = 4.0;
    return e;
}

a3t::StemPose homeAt(double elevation)
{
    a3t::StemPose pose;
    pose.elevation = elevation;
    return pose;
}
} // namespace

TEST(HeightCurve, NothingSetIsTheShapesOwnAndSaysSo)
{
    const auto orbit = heightcurve::inForce(shotOf(a3t::Shape::orbit), homeAt(10.0), 4);
    EXPECT_DOUBLE_EQ(orbit.base, 10.0) << "the home height";
    EXPECT_DOUBLE_EQ(orbit.depth, 0.0) << "no wave of its own";
    EXPECT_DOUBLE_EQ(orbit.rate, 1.0);
    EXPECT_TRUE(orbit.baseOwn);
    EXPECT_TRUE(orbit.depthOwn);
    EXPECT_TRUE(orbit.rateOwn);

    const auto rise = heightcurve::inForce(shotOf(a3t::Shape::rise), homeAt(10.0), 4);
    EXPECT_NEAR(rise.depth, 50.0, 0.5) << "RISE climbs from the home height to its top (60)";
}

TEST(HeightCurve, AValueTheUserSetIsShownAsSet)
{
    auto shot = shotOf(a3t::Shape::orbit);
    shot.elevBase = 20.0;
    shot.elevDepth = 30.0;
    shot.elevRate = 2.0;
    const auto shown = heightcurve::inForce(shot, homeAt(10.0), 4);
    EXPECT_DOUBLE_EQ(shown.base, 20.0);
    EXPECT_DOUBLE_EQ(shown.depth, 30.0);
    EXPECT_DOUBLE_EQ(shown.rate, 2.0);
    EXPECT_FALSE(shown.baseOwn);
    EXPECT_FALSE(shown.depthOwn);
    EXPECT_FALSE(shown.rateOwn);
}

TEST(HeightCurve, TheCurveIsTheElevationAcrossTheShot)
{
    auto shot = shotOf(a3t::Shape::orbit);
    const auto flat = heightcurve::elevations(shot, homeAt(10.0), 4, 32);
    ASSERT_EQ(flat.size(), 32u);
    for (const auto e : flat)
        EXPECT_NEAR(e, 10.0f, 1e-3f) << "nothing set: ORBIT keeps its height";

    shot.elevBase = 0.0;
    shot.elevDepth = 30.0;
    const auto wave = heightcurve::elevations(shot, homeAt(10.0), 4, 33);
    EXPECT_NEAR(wave.front(), 0.0f, 0.5f) << "from the base";
    EXPECT_NEAR(*std::max_element(wave.begin(), wave.end()), 30.0f, 0.5f) << "up by the depth";
    EXPECT_NEAR(wave[16], 30.0f, 0.5f) << "one cycle: the top halfway";
}

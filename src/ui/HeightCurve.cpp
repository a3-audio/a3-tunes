// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "HeightCurve.h"

#include <A3tAdapter.h>
#include <MotionLite.h>

#include <algorithm>

namespace heightcurve
{
namespace
{
motionlite::ElevationMod modOf(const a3t::Event& shot)
{
    motionlite::ElevationMod mod;
    if (shot.elevBase)
        mod.base = (float)*shot.elevBase;
    if (shot.elevDepth)
        mod.depth = (float)*shot.elevDepth;
    mod.rate = motionlite::validSpeed(shot.elevRate);
    mod.invert = shot.elevInvert;
    return mod;
}

spatial::Pose poseOf(a3t::StemPose home)
{
    return {(float)home.azimuth, (float)home.elevation, (float)home.width};
}

double lengthBeats(const a3t::Event& shot, int beatsPerBar)
{
    return shot.bars * (double)std::max(1, beatsPerBar);
}
} // namespace

std::vector<float> elevations(const a3t::Event& shot, a3t::StemPose home, int beatsPerBar, int samples)
{
    std::vector<float> out;
    if (samples <= 0)
        return out;
    const auto length = lengthBeats(shot, beatsPerBar);
    const auto shape = a3tadapter::shapeOf(shot.shape);
    const auto mod = modOf(shot);
    out.reserve((size_t)samples);
    for (int i = 0; i < samples; ++i)
    {
        const auto t = length * (double)i / (double)samples;
        out.push_back(motionlite::shapePose(shape, poseOf(home), t, length, shot.seed, shot.reversed, shot.speed, mod).elevation);
    }
    return out;
}

InForce inForce(const a3t::Event& shot, a3t::StemPose home, int beatsPerBar)
{
    InForce shown;
    shown.baseOwn = !shot.elevBase.has_value();
    shown.depthOwn = !shot.elevDepth.has_value();
    shown.rateOwn = shot.elevRate == motionlite::defaultSpeed;
    shown.base = shot.elevBase.value_or(home.elevation);
    shown.rate = motionlite::validSpeed(shot.elevRate);
    if (shot.elevDepth)
    {
        shown.depth = *shot.elevDepth;
        return shown;
    }
    // The shape's own depth: RISE climbs to its top, the others have none. Read off the engine's own curve, upright.
    if (shot.shape != a3t::Shape::rise)
        return shown;
    auto upright = shot;
    upright.elevInvert = false;
    constexpr int samples = 256;
    const auto curve = elevations(upright, home, beatsPerBar, samples);
    shown.depth = (double)*std::max_element(curve.begin(), curve.end()) - shown.base;
    return shown;
}
} // namespace heightcurve

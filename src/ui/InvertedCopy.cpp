// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "InvertedCopy.h"

#include "EditFlow.h"

#include <A3tAdapter.h>
#include <MotionLite.h>

#include <algorithm>
#include <cmath>

namespace invertedcopy
{
namespace
{
constexpr double tolerance = 1e-3;  // degrees: closer is the same place
constexpr double justBefore = 1e-6; // beats: the shot's last instant (at its length the engine is home again)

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

spatial::Pose poseOf(a3t::StemPose pose)
{
    return {(float)pose.azimuth, (float)pose.elevation, (float)pose.width};
}

double lengthOf(const a3t::Event& shot)
{
    return motionlite::shotLengthBeats(shot.bars);
}

// What the deck plays `t` beats into the shot: its home is the stem's pose there (DeckMotion::applyHomes).
spatial::Pose played(const std::vector<a3t::Event>& events, const a3t::Event& shot, double t, a3t::StemPose lane)
{
    const auto home = a3t::poseAt(events, shot.stem, shot.beat + t, lane);
    return motionlite::shapePose(a3tadapter::shapeOf(shot.shape), poseOf(home), t, lengthOf(shot), shot.seed,
                                 shot.reversed, shot.speed, modOf(shot));
}

// How far the shot's height has gone on its way at its end, 0 to 1: RISE's climb, the others' wave. The engine's own
// curve, read off a wave from 0 by 1 degree.
double endFraction(const a3t::Event& shot)
{
    motionlite::ElevationMod probe;
    probe.base = 0.0f;
    probe.depth = 1.0f;
    probe.rate = motionlite::validSpeed(shot.elevRate);
    const auto shape = shot.shape == a3t::Shape::rise ? motionlite::Shape::rise : motionlite::Shape::orbit;
    const auto length = lengthOf(shot);
    return motionlite::shapePose(shape, {}, length - justBefore, length, 0, false, motionlite::defaultSpeed, probe)
        .elevation;
}

double rounded(double degrees)
{
    return std::round(degrees * 1000.0) / 1000.0;
}

bool samePlace(double azimuthA, double elevationA, double azimuthB, double elevationB)
{
    return std::abs(std::remainder(azimuthA - azimuthB, 360.0)) <= tolerance
           && std::abs(elevationA - elevationB) <= tolerance;
}

// The height back: from where the original's height ends (`end`) to where it started. A wave that comes back by
// itself is kept; else the end is the base and the way back the depth, at the original's rate.
void heightBack(a3t::Event& copy, double start, double end)
{
    const auto fraction = endFraction(copy);
    if (std::abs(start - end) <= tolerance || fraction <= tolerance)
        return;
    copy.elevBase = rounded(std::clamp(end, a3t::minElevationDegrees, a3t::maxElevationDegrees));
    copy.elevDepth = rounded(std::min(a3t::maxElevationDegrees, std::abs(start - end) / fraction));
    copy.elevInvert = start < end;
}

// The position event in force at `beat` (the last active one at or before it); null: the stem's default.
const a3t::Event* positionInForce(const std::vector<a3t::Event>& events, int stem, double beat)
{
    for (auto it = events.rbegin(); it != events.rend(); ++it)
        if (it->stem == stem && it->beat <= beat && it->active && a3t::EventList::slotKind(*it) == 0)
            return &*it;
    return nullptr;
}

// The stem's position at `beat`: the position event there edited (a reset there replaced), else one made.
std::string putPosition(EventDocument& document, int stem, double beat, a3t::EventType type, double azimuth,
                        double elevation)
{
    const auto at = document.indexAt(stem, beat, a3t::EventType::setpos);
    a3t::Event position;
    position.type = type;
    position.stem = stem;
    position.beat = beat;
    position.origin = a3t::Origin::hand;
    position.width = a3t::poseAt(document.events(), stem, beat, {}).width;
    position.azimuth = rounded(azimuth);
    position.elevation = rounded(std::clamp(elevation, -90.0, 90.0));
    return (at >= 0 ? document.replaceEvent(at, position) : document.insertEvent(position)).error;
}

a3t::Event copyOf(const a3t::Event& shot, const std::vector<a3t::Event>& events, a3t::StemPose lane, int beatsPerBar)
{
    auto copy = editflow::duplicateOf(shot, beatsPerBar);
    if (shot.shape == a3t::Shape::orbit || shot.shape == a3t::Shape::ping)
        copy.reversed = !shot.reversed;
    // SCAT's wave rides on its hits; it starts from the home height, the others from their first sample's.
    const auto start = shot.shape == a3t::Shape::scat
                           ? std::clamp(a3t::poseAt(events, shot.stem, shot.beat, lane).elevation,
                                        a3t::minElevationDegrees, a3t::maxElevationDegrees)
                           : (double)played(events, shot, 0.0, lane).elevation;
    heightBack(copy, start, played(events, shot, lengthOf(shot) - justBefore, lane).elevation);
    return copy;
}
} // namespace

Result insert(EventDocument& document, a3t::Event shot, a3t::StemPose lane, int beatsPerBar)
{
    Result out;
    const auto before = document.events();
    out.copy = copyOf(shot, before, lane, beatsPerBar);
    const auto stem = shot.stem;
    const auto beat = out.copy.beat;
    const auto copyEnd = editflow::endBeat(out.copy, beatsPerBar);
    const auto last = played(before, shot, lengthOf(shot) - justBefore, lane);
    const auto heldAtStart = a3t::poseAt(before, stem, beat, lane);
    const auto heldAfter = a3t::poseAt(before, stem, copyEnd, lane);
    const auto* inForceAfter = positionInForce(before, stem, copyEnd);
    const auto afterType = inForceAfter != nullptr && inForceAfter->type == a3t::EventType::setpos
                               ? a3t::EventType::setpos
                               : a3t::EventType::resetpos;

    if (const auto inserted = document.insertEvent(out.copy); !inserted.ok())
    {
        out.error = inserted.error;
        return out;
    }
    if (!samePlace(last.azimuth, last.elevation, heldAtStart.azimuth, heldAtStart.elevation))
        out.notice = putPosition(document, stem, beat, a3t::EventType::setpos, last.azimuth, last.elevation);

    const auto nowAfter = a3t::poseAt(document.events(), stem, copyEnd, lane);
    const bool slotFree = document.indexAt(stem, copyEnd, a3t::EventType::setpos) < 0;
    if (out.notice.empty() && slotFree
        && !samePlace(nowAfter.azimuth, nowAfter.elevation, heldAfter.azimuth, heldAfter.elevation))
        out.notice = putPosition(document, stem, copyEnd, afterType, heldAfter.azimuth, heldAfter.elevation);
    return out;
}
} // namespace invertedcopy

// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <SphereView.h>

#include <algorithm>
#include <cmath>
#include <deque>
#include <vector>

// Where a deck's stems were a moment ago: the tails of its dome. Pure: whoever feeds it gives the clock, in seconds.
namespace tail
{
constexpr double seconds = 1.4; // how long a place is remembered (decided 2026-12-23: seconds, it works without a grid)
constexpr double cutDegrees = 60.0; // further than this between two looks is a cut (a SETPOS), not a path

// Whether a playhead went from `before` to `after` other than by playing for `elapsed` seconds: a hot cue, a loop's
// way back, a search. A tempo knob at its end and a late timer are still playing.
inline bool playheadJumped(double before, double after, double elapsed)
{
    constexpr double rounding = 0.001, lateness = 0.25, fastest = 2.0;
    const auto moved = after - before;
    return moved < -rounding || moved > fastest * elapsed + lateness;
}

// The angle between two directions as heard, so it holds straight up too, where the azimuth says nothing.
inline double degreesBetween(const StemDirection& a, const StemDirection& b)
{
    const auto radians = [](float degrees) { return degrees * juce::MathConstants<double>::pi / 180.0; };
    const auto cosine = std::sin(radians(a.elevation)) * std::sin(radians(b.elevation))
                        + std::cos(radians(a.elevation)) * std::cos(radians(b.elevation))
                              * std::cos(radians(a.azimuth) - radians(b.azimuth));
    return std::acos(std::clamp(cosine, -1.0, 1.0)) * 180.0 / juce::MathConstants<double>::pi;
}

class Memory
{
public:
    void take(const std::vector<StemDirection>& stems, double now)
    {
        if (stems.size() != paths.size())
            paths.assign(stems.size(), {});
        for (size_t stem = 0; stem < stems.size(); ++stem)
            extend(paths[stem], {stems[stem], now});
    }
    void clear() { paths.clear(); }
    // One tail a stem, oldest place first, the last one where it is now (age 0). A stem that did not move has none.
    std::vector<std::vector<SphereView::TailPoint>> tails(double now) const
    {
        std::vector<std::vector<SphereView::TailPoint>> result;
        for (const auto& path : paths)
        {
            auto& tail = result.emplace_back();
            for (const auto& place : path)
                if (now - place.time <= seconds)
                    tail.push_back({place.direction.azimuth, place.direction.elevation, (float)((now - place.time) / seconds)});
            if (tail.size() < 2)
                tail.clear();
        }
        return result;
    }

private:
    struct Place
    {
        StemDirection direction;
        double time;
    };

    static bool samePlace(const StemDirection& a, const StemDirection& b)
    {
        return juce::exactlyEqual(a.azimuth, b.azimuth) && juce::exactlyEqual(a.elevation, b.elevation);
    }

    static void extend(std::deque<Place>& path, const Place& place)
    {
        while (!path.empty() && place.time - path.front().time > seconds)
            path.pop_front();
        if (!path.empty() && degreesBetween(path.back().direction, place.direction) > cutDegrees)
            path.clear();
        if (!path.empty() && samePlace(path.back().direction, place.direction))
            path.back().time = place.time; // it stands: still here now, and the way to here runs out
        else
            path.push_back(place);
    }

    std::vector<std::deque<Place>> paths;
};
} // namespace tail

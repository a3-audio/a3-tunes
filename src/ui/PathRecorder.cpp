// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "PathRecorder.h"

#include <algorithm>
#include <cmath>

namespace
{
// -180 <= azimuth < 180, as the panel and StemDeck keep it; a3t::poseAt takes the shortest arc
// between two points, so a drag over the back stays behind.
double wrapDegrees(double degrees)
{
    return degrees - 360.0 * std::floor((degrees + 180.0) / 360.0);
}

double radians(double degrees)
{
    return degrees * juce::MathConstants<double>::pi / 180.0;
}

template <typename Point>
void dropFrom(std::vector<Point>& path, double offset)
{
    path.erase(std::remove_if(path.begin(), path.end(), [offset](const Point& p) { return p.beatOffset >= offset; }),
               path.end());
}

template <typename Point>
double lastOffset(const std::vector<Point>& path, double before)
{
    double result = 0.0;
    for (const auto& p : path)
        if (p.beatOffset < before)
            result = std::max(result, p.beatOffset);
    return result;
}
} // namespace

PathRecorder::PathRecorder(EventDocument& doc) : document(doc)
{
}

PathRecorder::~PathRecorder()
{
    end();
}

void PathRecorder::setSnap(std::optional<double> divisionBeats)
{
    division = divisionBeats && *divisionBeats > 0.0 ? divisionBeats : std::nullopt;
}

bool PathRecorder::widthEvent() const
{
    return document.events()[(size_t)index].type == a3t::EventType::setwidth;
}

bool PathRecorder::begin(int eventIndex, double startBeat)
{
    end();
    why = {};
    const auto& events = document.events();
    if (eventIndex < 0 || eventIndex >= (int)events.size())
    {
        why = "No event to record into";
        return false;
    }
    const auto& event = events[(size_t)eventIndex];
    if (event.type != a3t::EventType::setpos && event.type != a3t::EventType::setwidth)
    {
        why = "Only a Pos set or a Width set has a path to record";
        return false;
    }
    if (!std::isfinite(startBeat) || startBeat < event.beat)
    {
        why = "The playhead is before the event: move it into the event to record its path";
        return false;
    }
    index = eventIndex;
    cutOffset = startBeat - event.beat;
    cut = false;
    stopped = false;
    last.reset();
    held.reset();
    document.beginGroup();
    return true;
}

void PathRecorder::end()
{
    if (index < 0)
        return;
    document.endGroup();
    index = -1;
}

bool PathRecorder::add(double beat, double azimuth, double elevation)
{
    if (!recording() || widthEvent())
        return false;
    return addSample(beat, wrapDegrees(azimuth), juce::jlimit(-90.0, 90.0, elevation));
}

bool PathRecorder::addWidth(double beat, double width)
{
    if (!recording() || !widthEvent())
        return false;
    return addSample(beat, juce::jlimit(a3t::minWidthDegrees, a3t::maxWidthDegrees, width), 0.0);
}

double PathRecorder::distance(const Sample& x, const Sample& y) const
{
    if (widthEvent())
        return std::abs(x.a - y.a);
    // The angle between the two directions on the sphere.
    const auto cosine = std::sin(radians(x.b)) * std::sin(radians(y.b))
                        + std::cos(radians(x.b)) * std::cos(radians(y.b)) * std::cos(radians(x.a - y.a));
    return std::acos(juce::jlimit(-1.0, 1.0, cosine)) * 180.0 / juce::MathConstants<double>::pi;
}

bool PathRecorder::addSample(double beat, double a, double b)
{
    if (stopped)
        return false;
    if (!std::isfinite(beat) || !std::isfinite(a) || !std::isfinite(b))
        return true;
    const auto& event = document.events()[(size_t)index];
    const auto kept = widthEvent() ? lastOffset(event.widthPath, cutOffset) : lastOffset(event.path, cutOffset);
    const auto floor = last ? last->offset : kept;

    if (division)
    {
        const Sample sample{std::round(beat / *division) * *division - event.beat, a, b};
        if (sample.offset <= 0.0 || (!last && sample.offset <= kept) || (last && sample.offset < last->offset))
            return true;
        return append(sample, last && sample.offset == last->offset);
    }

    const Sample sample{beat - event.beat, a, b};
    if (sample.offset <= floor)
        return true;
    if (last)
    {
        if (sample.offset - last->offset < minBeatStep)
            return true;
        if (distance(sample, *last) < minDegrees)
        {
            held = sample;
            return true;
        }
        if (held && held->offset - last->offset >= minBeatStep && sample.offset - held->offset >= minBeatStep)
            if (!append(*held, false))
                return false;
    }
    held.reset();
    return append(sample, false);
}

bool PathRecorder::append(const Sample& sample, bool replaceLast)
{
    auto changed = document.events()[(size_t)index];
    const auto width = changed.type == a3t::EventType::setwidth;
    if (!cut)
    {
        if (width)
            dropFrom(changed.widthPath, cutOffset);
        else
            dropFrom(changed.path, cutOffset);
        cut = true;
    }
    if (replaceLast)
    {
        if (width)
            changed.widthPath.pop_back();
        else
            changed.path.pop_back();
    }
    const auto points = width ? changed.widthPath.size() : changed.path.size();
    if ((int)points >= a3t::maxPathPoints)
        return stop("A path holds at most " + juce::String(a3t::maxPathPoints) + " points: REC stopped");
    if (sample.offset > a3t::maxPathBeats)
        return stop("A path is at most " + juce::String((int)a3t::maxPathBeats) + " beats long: REC stopped");
    if (width)
        changed.widthPath.push_back({sample.offset, sample.a});
    else
        changed.path.push_back({sample.offset, sample.a, sample.b});
    changed.origin = a3t::Origin::hand;

    const auto edit = document.replaceEvent(index, std::move(changed));
    if (!edit.ok())
        return stop(edit.error + ": REC stopped");
    index = edit.index;
    last = sample;
    return true;
}

bool PathRecorder::stop(const juce::String& reason)
{
    stopped = true;
    why = reason;
    return false;
}

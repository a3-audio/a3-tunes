// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "SphereRec.h"

#include <algorithm>
#include <cmath>

namespace
{
double wrapDegrees(double degrees)
{
    return degrees - 360.0 * std::floor((degrees + 180.0) / 360.0);
}
} // namespace

SphereRec::SphereRec(EventDocument& doc) : document(doc), recorder(doc)
{
}

SphereRec::~SphereRec()
{
    release();
}

a3t::EventType SphereRec::kind() const
{
    return target == Target::width ? a3t::EventType::setwidth : a3t::EventType::setpos;
}

// The selected event when it is of the target's kind, else a new one (or the one already on that
// slot); -1 with why set when there is none.
int SphereRec::targetEvent(const Value& value, double playheadBeat, bool playing, int shownStem)
{
    const auto selected = document.selected();
    if (selected >= 0 && document.events()[(size_t)selected].type == kind())
        return selected;

    a3t::Event event;
    event.type = kind();
    event.stem = selected >= 0 ? document.events()[(size_t)selected].stem : shownStem;
    event.beat = std::max(0.0, playing ? std::floor(playheadBeat) : std::round(playheadBeat));
    event.origin = a3t::Origin::hand;
    // It starts where the hand put it; the other values as the stem stands there.
    const auto pose = a3t::poseAt(document.events(), event.stem, event.beat, {});
    event.azimuth = target == Target::position ? wrapDegrees(value.azimuth) : pose.azimuth;
    event.elevation = target == Target::position ? juce::jlimit(-90.0, 90.0, value.elevation) : pose.elevation;
    event.width = target == Target::width ? juce::jlimit(a3t::minWidthDegrees, a3t::maxWidthDegrees, value.width)
                                          : pose.width;

    const auto& events = document.events();
    for (int i = 0; i < (int)events.size(); ++i)
        if (events[(size_t)i].type == kind() && events[(size_t)i].stem == event.stem
            && events[(size_t)i].beat == event.beat)
            return document.select(i);

    const auto edit = document.insertEvent(std::move(event));
    if (!edit.ok())
    {
        why = edit.error;
        return -1;
    }
    return document.select(edit.index);
}

bool SphereRec::press(Target newTarget, Value value, double playheadBeat, bool playing, int shownStem)
{
    release();
    why = {};
    if (!std::isfinite(playheadBeat))
    {
        why = "No playhead beat to record at";
        return false;
    }
    target = newTarget;
    isPlaying = playing;
    document.beginGroup();
    isPressed = true;
    index = targetEvent(value, playheadBeat, playing, shownStem);
    if (index < 0)
    {
        release();
        return false;
    }
    if (!playing)
    {
        setStart(value);
        return true;
    }
    if (!recorder.begin(index, playheadBeat))
    {
        why = recorder.problem();
        index = -1;
        return false;
    }
    record(value, playheadBeat);
    return true;
}

void SphereRec::move(Value value, double playheadBeat)
{
    if (!isPressed || index < 0)
        return;
    if (isPlaying)
        record(value, playheadBeat);
    else
        setStart(value);
}

void SphereRec::tick(double playheadBeat)
{
    if (isPressed && isPlaying && index >= 0)
        record(last, playheadBeat);
}

void SphereRec::release()
{
    if (!isPressed)
        return;
    recorder.end();
    document.endGroup();
    isPressed = false;
    index = -1;
}

void SphereRec::setStart(const Value& value)
{
    last = value;
    auto changed = document.events()[(size_t)index];
    if (target == Target::width)
        changed.width = juce::jlimit(a3t::minWidthDegrees, a3t::maxWidthDegrees, value.width);
    else
    {
        changed.azimuth = wrapDegrees(value.azimuth);
        changed.elevation = juce::jlimit(-90.0, 90.0, value.elevation);
    }
    changed.origin = a3t::Origin::hand;
    if (changed == document.events()[(size_t)index])
        return;
    const auto edit = document.replaceEvent(index, std::move(changed));
    if (!edit.ok())
    {
        why = edit.error;
        return;
    }
    index = edit.index;
}

void SphereRec::record(const Value& value, double beat)
{
    last = value;
    const auto added = target == Target::width ? recorder.addWidth(beat, value.width)
                                               : recorder.add(beat, value.azimuth, value.elevation);
    if (!added && why.isEmpty())
        why = recorder.problem();
    index = recorder.eventIndex() >= 0 ? recorder.eventIndex() : index;
}

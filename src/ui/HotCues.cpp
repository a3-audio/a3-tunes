// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "HotCues.h"

#include "CueRoles.h"

#include <GridEdit.h>

#include <algorithm>
#include <cmath>

namespace
{
// One frame at 44.1 kHz short of the end: a cue on the very last sample would play nothing, and
// the player restarts a deck that is asked to play from its end.
constexpr double lastFrameSeconds = 1.0 / 44100.0;
} // namespace

HotCues::HotCues(const std::vector<a3t::Cue>& cues)
{
    for (const auto& cue : cues)
        if (padSlot(cue) && !slots[(size_t)cue.slot])
            slots[(size_t)cue.slot] = cue;
}

bool HotCues::isSet(int pad) const
{
    return pad >= 0 && pad < pads && slots[(size_t)pad].has_value();
}

double HotCues::timeOf(int pad) const
{
    return isSet(pad) ? slots[(size_t)pad]->time : 0.0;
}

juce::Colour HotCues::colourOf(int pad) const
{
    return isSet(pad) ? colourOfCue(*slots[(size_t)pad]) : defaultColour();
}

juce::String HotCues::colourTextOf(int pad) const
{
    return isSet(pad) ? slots[(size_t)pad]->colour : juce::String();
}

juce::String HotCues::nameOf(int pad) const
{
    return isSet(pad) ? slots[(size_t)pad]->name : juce::String();
}

HotCues::Press HotCues::press(int pad, double seconds, double lengthSeconds)
{
    if (pad < 0 || pad >= pads)
        return {};
    auto& slot = slots[(size_t)pad];
    if (armed)
    {
        if (!slot)
            return {}; // stays armed: nothing there to delete
        const auto was = slot->time;
        slot.reset();
        armed = false;
        changed = true;
        return {Action::deleted, was};
    }
    if (slot)
        return {Action::jump, slot->time};

    const auto latest = std::max(0.0, lengthSeconds - lastFrameSeconds);
    a3t::Cue cue;
    cue.kind = a3t::Cue::Kind::hot;
    cue.slot = pad;
    cue.time = std::clamp(seconds, 0.0, latest); // no colour of its own: its name gives it its role's
    slot = cue;
    changed = true;
    return {Action::set, cue.time};
}

void HotCues::setName(int pad, const juce::String& text)
{
    if (!isSet(pad) || slots[(size_t)pad]->name == text)
        return;
    slots[(size_t)pad]->name = text;
    changed = true;
}

void HotCues::setColour(int pad, juce::Colour colour)
{
    if (!isSet(pad))
        return;
    const auto text = colourText(colour);
    if (slots[(size_t)pad]->colour == text)
        return;
    slots[(size_t)pad]->colour = text;
    changed = true;
}

void HotCues::put(int pad, double seconds, double lengthSeconds)
{
    if (pad < 0 || pad >= pads)
        return;
    const auto latest = std::max(0.0, lengthSeconds - lastFrameSeconds);
    const auto time = std::clamp(seconds, 0.0, latest);
    auto& slot = slots[(size_t)pad];
    if (slot && slot->time == time)
        return;
    if (!slot)
    {
        a3t::Cue cue;
        cue.kind = a3t::Cue::Kind::hot;
        cue.slot = pad;
        slot = cue;
    }
    slot->time = time;
    changed = true;
}

void HotCues::remove(int pad)
{
    if (!isSet(pad))
        return;
    slots[(size_t)pad].reset();
    changed = true;
}

void HotCues::takePads(const HotCues& from)
{
    slots = from.slots;
    changed = true;
}

void HotCues::adopt(int pad, double seconds)
{
    if (pad < 0 || pad >= pads || slots[(size_t)pad])
        return;
    a3t::Cue cue;
    cue.kind = a3t::Cue::Kind::hot;
    cue.slot = pad;
    cue.time = std::max(0.0, seconds);
    slots[(size_t)pad] = cue;
}

std::vector<a3t::Cue> HotCues::mergedInto(const std::vector<a3t::Cue>& fileCues) const
{
    std::vector<a3t::Cue> merged;
    std::array<bool, (size_t)pads> placed{};
    for (const auto& cue : fileCues)
    {
        if (!padSlot(cue))
        {
            merged.push_back(cue);
            continue;
        }
        const auto pad = (size_t)cue.slot;
        if (slots[pad] && !placed[pad])
        {
            merged.push_back(*slots[pad]); // the pad's own: unchanged ones are the file's cue as read
            placed[pad] = true;
        }
    }
    for (size_t pad = 0; pad < slots.size(); ++pad)
        if (slots[pad] && !placed[pad])
            merged.push_back(*slots[pad]);
    return merged;
}

juce::String HotCues::letter(int pad)
{
    return juce::String::charToString((juce::juce_wchar)('A' + pad));
}

juce::Colour HotCues::colourOfCue(const a3t::Cue& cue)
{
    if (const auto own = parseColour(cue.colour))
        return *own;
    return juce::Colour(cueroles::colourOf(cueroles::roleOfName(cue.name)));
}

juce::Colour HotCues::defaultColour()
{
    return juce::Colour(cueroles::colourOf(cueroles::Role::manual));
}

std::optional<juce::Colour> HotCues::parseColour(const juce::String& text)
{
    auto digits = text.trim();
    if (digits.startsWithChar('#'))
        digits = digits.substring(1);
    if (digits.length() != 6 && digits.length() != 8)
        return std::nullopt;
    if (!digits.containsOnly("0123456789abcdefABCDEF"))
        return std::nullopt;
    const auto value = (juce::uint32)digits.getHexValue64();
    return juce::Colour(digits.length() == 6 ? (0xff000000u | value) : value);
}

juce::String HotCues::colourText(juce::Colour colour)
{
    return "#" + juce::String::toHexString((int)colour.getRed()).paddedLeft('0', 2)
           + juce::String::toHexString((int)colour.getGreen()).paddedLeft('0', 2)
           + juce::String::toHexString((int)colour.getBlue()).paddedLeft('0', 2);
}

namespace hotcues
{
bool same(const a3t::Cue& a, const a3t::Cue& b)
{
    return a.kind == b.kind && a.slot == b.slot && a.time == b.time && a.colour == b.colour && a.name == b.name
           && juce::JSON::toString(a.extra) == juce::JSON::toString(b.extra);
}

bool same(const std::vector<a3t::Cue>& a, const std::vector<a3t::Cue>& b)
{
    return std::equal(a.begin(), a.end(), b.begin(), b.end(), [](const a3t::Cue& x, const a3t::Cue& y) { return same(x, y); });
}

double cueTime(double playheadSeconds, Grid grid, bool quantize)
{
    if (!quantize || grid.bpm <= 0.0)
        return playheadSeconds;
    return std::max(0.0, GridEdit::snappedPoint({grid.bpm, grid.firstBeat}, playheadSeconds));
}
} // namespace hotcues

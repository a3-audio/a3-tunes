// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "LoopModel.h"

#include <GridEdit.h>

#include <algorithm>
#include <cmath>

namespace
{
constexpr double rounding = 1e-5; // seconds: less than a frame

double beatSeconds(hotcues::Grid grid)
{
    return 60.0 / grid.bpm;
}

double minimumFor(hotcues::Grid grid)
{
    return grid.bpm > 0.0 ? LoopModel::minBeats * beatSeconds(grid) : LoopModel::minSeconds;
}

bool sameRange(LoopModel::Range a, LoopModel::Range b)
{
    return a.in == b.in && a.out == b.out;
}
} // namespace

LoopModel::LoopModel(const std::vector<a3t::Loop>& fileLoops)
{
    for (const auto& loop : fileLoops)
        if (padSlot(loop) && !slots[(size_t)loop.slot])
            slots[(size_t)loop.slot] = loop;
}

bool LoopModel::hasLoop(int p) const
{
    return validPad(p) && slots[(size_t)p].has_value();
}

std::optional<LoopModel::Range> LoopModel::rangeOf(int p) const
{
    if (!hasLoop(p))
        return std::nullopt;
    return Range{slots[(size_t)p]->in, slots[(size_t)p]->out};
}

// `range` inside [0, length] and at least `minimum` long, or none.
std::optional<LoopModel::Range> LoopModel::held(Range range, double lengthSeconds, double minimum) const
{
    const auto end = lengthSeconds > 0.0 ? lengthSeconds : range.out;
    Range kept{std::clamp(range.in, 0.0, end), std::clamp(range.out, 0.0, end)};
    if (kept.length() < minimum - 1e-9)
        return std::nullopt;
    return kept;
}

bool LoopModel::setLoop(int p, Range range, double lengthSeconds)
{
    if (!validPad(p))
        return false;
    const auto kept = held(range, lengthSeconds, minSeconds);
    if (!kept)
        return false;
    auto& slot = slots[(size_t)p];
    if (slot && sameRange({slot->in, slot->out}, *kept))
        return true;
    if (!slot)
    {
        slot = a3t::Loop{};
        slot->slot = p;
    }
    slot->in = kept->in;
    slot->out = kept->out;
    if (pad == p)
        currentRange = kept;
    changed = true;
    return true;
}

void LoopModel::removeLoop(int p)
{
    if (!hasLoop(p))
        return;
    slots[(size_t)p].reset();
    if (pad == p)
        pad = -1;
    changed = true;
}

bool LoopModel::scale(int p, double factor, double lengthSeconds)
{
    const auto range = rangeOf(p);
    if (!range || factor <= 0.0)
        return false;
    auto out = range->in + std::max(minSeconds, range->length() * factor);
    if (lengthSeconds > 0.0)
        out = std::min(out, lengthSeconds);
    return setLoop(p, {range->in, out}, lengthSeconds);
}

bool LoopModel::setLengthBeats(int p, double beats, hotcues::Grid grid, double lengthSeconds)
{
    const auto range = rangeOf(p);
    if (!range || grid.bpm <= 0.0 || beats < minBeats)
        return false;
    return setLoop(p, {range->in, range->in + beats * beatSeconds(grid)}, lengthSeconds);
}

std::optional<double> LoopModel::lengthBeats(int p, hotcues::Grid grid) const
{
    const auto range = rangeOf(p);
    if (!range || grid.bpm <= 0.0)
        return std::nullopt;
    return range->length() / beatSeconds(grid);
}

void LoopModel::takePads(const LoopModel& from)
{
    slots = from.slots;
    if (pad >= 0)
    {
        if (const auto range = rangeOf(pad))
            currentRange = range;
        else
            pad = -1;
    }
    changed = true;
}

void LoopModel::markIn(double seconds)
{
    marked = std::max(0.0, seconds);
}

LoopModel::Out LoopModel::markOut(double playheadSeconds, hotcues::Grid grid, bool quantize, double lengthSeconds)
{
    if (!marked)
        return Out::noIn;
    const auto in = *marked;
    if (playheadSeconds <= in)
        return Out::tooShort;
    auto out = playheadSeconds;
    if (quantize && grid.bpm > 0.0)
        out = GridEdit::snappedLoop({grid.bpm, grid.firstBeat}, in, playheadSeconds).end;
    out = std::max(out, in + minimumFor(grid));
    const auto kept = held({in, out}, lengthSeconds, std::min(minimumFor(grid), minSeconds));
    if (!kept)
        return Out::tooShort;
    currentRange = kept;
    pad = -1;
    isRunning = true;
    marked.reset();
    return Out::started;
}

LoopModel::Toggle LoopModel::toggle()
{
    if (!currentRange)
        return Toggle::none;
    isRunning = !isRunning;
    return isRunning ? Toggle::started : Toggle::ended;
}

bool LoopModel::startPad(int p)
{
    const auto range = rangeOf(p);
    if (!range)
        return false;
    currentRange = range;
    pad = p;
    isRunning = true;
    return true;
}

bool LoopModel::end()
{
    if (!isRunning)
        return false;
    isRunning = false;
    return true;
}

bool LoopModel::moveCurrent(double seconds, double lengthSeconds)
{
    if (!isRunning || !currentRange)
        return false;
    const Range moved{currentRange->in + seconds, currentRange->out + seconds};
    if (moved.in < -rounding || moved.out > lengthSeconds + rounding)
        return false;
    currentRange = Range{std::max(0.0, moved.in), std::min(lengthSeconds, moved.out)};
    pad = -1;
    return true;
}

bool LoopModel::startBeats(double in, double beats, hotcues::Grid grid, double lengthSeconds)
{
    if (grid.bpm <= 0.0 || beats < minBeats)
        return false;
    const auto from = std::max(0.0, in), out = from + beats * beatSeconds(grid);
    if (out > lengthSeconds + rounding)
        return false;
    currentRange = Range{from, std::min(out, lengthSeconds)};
    pad = -1;
    isRunning = true;
    marked.reset();
    return true;
}

LoopModel::Resize LoopModel::resizeCurrent(double seconds, hotcues::Grid grid, double lengthSeconds)
{
    if (seconds < minimumFor(grid) - 1e-9)
        return Resize::tooShort;
    const auto out = currentRange->in + seconds;
    if (out > lengthSeconds + rounding)
        return Resize::pastEnd;
    currentRange->out = std::min(out, lengthSeconds);
    pad = -1;
    return Resize::done;
}

LoopModel::Resize LoopModel::scaleCurrent(double factor, hotcues::Grid grid, double lengthSeconds)
{
    if (!isRunning || !currentRange)
        return Resize::none;
    return resizeCurrent(currentRange->length() * factor, grid, lengthSeconds);
}

LoopModel::Resize LoopModel::setCurrentBeats(double beats, hotcues::Grid grid, double lengthSeconds)
{
    if (!isRunning || !currentRange || grid.bpm <= 0.0)
        return Resize::none;
    return resizeCurrent(beats * beatSeconds(grid), grid, lengthSeconds);
}

std::optional<double> LoopModel::runningBeats(hotcues::Grid grid) const
{
    if (!isRunning || !currentRange || grid.bpm <= 0.0)
        return std::nullopt;
    return currentRange->length() / beatSeconds(grid);
}

void LoopModel::clearCurrent()
{
    currentRange.reset();
    marked.reset();
    isRunning = false;
    pad = -1;
}

bool LoopModel::assignCurrentToPad(int p)
{
    if (!currentRange || !validPad(p) || hasLoop(p))
        return false;
    const auto range = *currentRange;
    if (!setLoop(p, range, 0.0))
        return false;
    pad = p;
    return true;
}

std::vector<a3t::Loop> LoopModel::mergedInto(const std::vector<a3t::Loop>& fileLoops, const HotCues& cues) const
{
    const auto padLoop = [this, &cues](size_t p) {
        auto loop = *slots[p];
        loop.slot = (int)p;
        if (cues.isSet((int)p))
        {
            loop.name = cues.nameOf((int)p);
            loop.colour = cues.colourTextOf((int)p);
        }
        return loop;
    };
    std::vector<a3t::Loop> merged;
    std::array<bool, (size_t)pads> placed{};
    for (const auto& loop : fileLoops)
    {
        if (!padSlot(loop))
        {
            merged.push_back(loop);
            continue;
        }
        const auto p = (size_t)loop.slot;
        if (slots[p] && !placed[p])
        {
            merged.push_back(padLoop(p));
            placed[p] = true;
        }
    }
    for (size_t p = 0; p < slots.size(); ++p)
        if (slots[p] && !placed[p])
            merged.push_back(padLoop(p));
    return merged;
}

namespace cueloops
{
Press press(HotCues& cues, LoopModel& loops, int pad, double seconds, double lengthSeconds)
{
    Press result;
    if (pad < 0 || pad >= HotCues::pads)
        return result;
    if (cues.deleteArmed())
    {
        const auto hadLoop = loops.hasLoop(pad);
        const auto pressed = cues.press(pad, seconds, lengthSeconds);
        if (pressed.action == HotCues::Action::deleted || (hadLoop && !cues.isSet(pad)))
        {
            loops.removeLoop(pad);
            cues.setDeleteArmed(false);
            return {HotCues::Action::deleted, pressed.seconds};
        }
        return {pressed.action, pressed.seconds};
    }
    if (loops.hasLoop(pad))
    {
        loops.startPad(pad);
        result.action = HotCues::Action::jump;
        result.seconds = loops.rangeOf(pad)->in;
        result.loopStarted = true;
        return result;
    }
    if (!cues.isSet(pad) && loops.running() && loops.current())
    {
        const auto in = loops.current()->in;
        cues.put(pad, in, lengthSeconds);
        loops.assignCurrentToPad(pad);
        result.action = HotCues::Action::set;
        result.seconds = cues.timeOf(pad);
        result.loopStored = true;
        return result;
    }
    const auto pressed = cues.press(pad, seconds, lengthSeconds);
    result.action = pressed.action;
    result.seconds = pressed.seconds;
    if (pressed.action == HotCues::Action::jump)
        result.loopEnded = loops.end();
    return result;
}

bool same(const a3t::Loop& a, const a3t::Loop& b)
{
    return a.slot == b.slot && a.in == b.in && a.out == b.out && a.colour == b.colour && a.name == b.name
           && a.active == b.active && juce::JSON::toString(a.extra) == juce::JSON::toString(b.extra);
}

bool same(const std::vector<a3t::Loop>& a, const std::vector<a3t::Loop>& b)
{
    return std::equal(a.begin(), a.end(), b.begin(), b.end(), [](const a3t::Loop& x, const a3t::Loop& y) { return same(x, y); });
}

juce::String beatsText(double beats)
{
    const auto whole = [](double value) { return std::abs(value - std::round(value)) < 1e-6; };
    if (beats >= 4.0 && whole(beats / 4.0))
    {
        const auto bars = (int)std::round(beats / 4.0);
        return juce::String(bars) + (bars == 1 ? " BAR" : " BARS");
    }
    if (beats >= 1.0 && whole(beats))
    {
        const auto count = (int)std::round(beats);
        return juce::String(count) + (count == 1 ? " BEAT" : " BEATS");
    }
    for (const auto denominator : {2, 4, 8, 16})
        if (whole(beats * denominator) && std::round(beats * denominator) == 1.0)
            return "1/" + juce::String(denominator) + " BEAT";
    return juce::String(beats, 2) + " BEATS";
}

void adoptLoopStarts(HotCues& cues, const LoopModel& loops)
{
    for (int pad = 0; pad < HotCues::pads; ++pad)
        if (loops.hasLoop(pad) && !cues.isSet(pad))
            cues.adopt(pad, loops.rangeOf(pad)->in);
}
} // namespace cueloops

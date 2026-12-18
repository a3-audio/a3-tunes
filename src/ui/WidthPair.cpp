// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "WidthPair.h"

#include "EditFlow.h"

#include <algorithm>
#include <cmath>
#include <initializer_list>

namespace widthpair
{
namespace
{
using Type = a3t::EventType;

bool sameBeat(double a, double b)
{
    return std::abs(a - b) <= EventDocument::slotTolerance;
}

// The event in the stem's width slot at `beat` (a setwidth or a resetwidth); -1 if none.
int widthSlot(const EventDocument& document, int stem, double beat)
{
    return document.indexAt(stem, beat, Type::setwidth);
}

bool hasOwnWidth(const EventDocument& document, const a3t::Event& shot)
{
    return widthOf(document, shot) != nullptr;
}

// Another shot of the stem (none at the beats in `skip`, the shot being edited) whose pair ends at `beat`: its reset
// belongs there.
bool anotherPairEndsAt(const EventDocument& document, int stem, double beat, int beatsPerBar,
                       std::initializer_list<double> skip)
{
    return std::any_of(document.events().begin(), document.events().end(), [&](const a3t::Event& e) {
        if (e.type != Type::shot || e.stem != stem)
            return false;
        if (std::any_of(skip.begin(), skip.end(), [&](double s) { return sameBeat(e.beat, s); }))
            return false;
        return sameBeat(editflow::endBeat(e, beatsPerBar), beat) && hasOwnWidth(document, e);
    });
}

a3t::Event resetAt(int stem, double beat)
{
    a3t::Event reset;
    reset.type = Type::resetwidth;
    reset.stem = stem;
    reset.beat = beat;
    reset.origin = a3t::Origin::hand;
    return reset;
}

// `event` into the slot at its beat: the one there replaced, else inserted.
std::string put(EventDocument& document, const a3t::Event& event)
{
    const auto at = widthSlot(document, event.stem, event.beat);
    return (at >= 0 ? document.replaceEvent(at, event) : document.insertEvent(event)).error;
}

// The reset where a pair ends, unless a width event holds that slot already (a setwidth there wins).
std::string putReset(EventDocument& document, int stem, double beat)
{
    if (widthSlot(document, stem, beat) >= 0)
        return {};
    return document.insertEvent(resetAt(stem, beat)).error;
}

// The pair of `shot` taken out; shots at the beats in `skip` are the one being edited and own no reset elsewhere.
void clearSkipping(EventDocument& document, const a3t::Event& shot, int beatsPerBar, std::initializer_list<double> skip)
{
    const auto start = widthSlot(document, shot.stem, shot.beat);
    if (start < 0 || document.events()[(size_t)start].type != Type::setwidth)
        return;
    if (anotherPairEndsAt(document, shot.stem, shot.beat, beatsPerBar, skip))
        document.replaceEvent(start, resetAt(shot.stem, shot.beat));
    else
        document.eraseEvent(start);
    const auto endBeat = editflow::endBeat(shot, beatsPerBar);
    const auto end = widthSlot(document, shot.stem, endBeat);
    if (end < 0 || document.events()[(size_t)end].type != Type::resetwidth)
        return;
    if (!anotherPairEndsAt(document, shot.stem, endBeat, beatsPerBar, skip))
        document.eraseEvent(end);
}

// The setwidth `width` (its width and path) at the shot's start, its reset at the shot's end.
std::string putPair(EventDocument& document, const a3t::Event& shot, a3t::Event width, int beatsPerBar)
{
    width.type = Type::setwidth;
    width.stem = shot.stem;
    width.beat = shot.beat;
    width.origin = a3t::Origin::hand;
    if (auto refused = put(document, width); !refused.empty())
        return refused;
    return putReset(document, shot.stem, editflow::endBeat(shot, beatsPerBar));
}
} // namespace

const a3t::Event* widthOf(const EventDocument& document, const a3t::Event& shot)
{
    const auto at = widthSlot(document, shot.stem, shot.beat);
    if (at < 0 || document.events()[(size_t)at].type != Type::setwidth)
        return nullptr;
    return &document.events()[(size_t)at];
}

std::string set(EventDocument& document, a3t::Event shot, double degrees, int beatsPerBar)
{
    a3t::Event width;
    if (const auto* own = widthOf(document, shot))
        width = *own;
    width.width = std::clamp(degrees, a3t::minWidthDegrees, a3t::maxWidthDegrees);
    width.widthPath.clear(); // the tile's width holds the shot through
    return putPair(document, shot, width, beatsPerBar);
}

void clear(EventDocument& document, a3t::Event shot, int beatsPerBar)
{
    clearSkipping(document, shot, beatsPerBar, {shot.beat});
}

std::string follow(EventDocument& document, a3t::Event before, a3t::Event after, int beatsPerBar)
{
    const auto* own = widthOf(document, before);
    if (own == nullptr)
        return {};
    if (sameBeat(before.beat, after.beat)
        && sameBeat(editflow::endBeat(before, beatsPerBar), editflow::endBeat(after, beatsPerBar)))
        return {};
    const auto width = *own;
    clearSkipping(document, before, beatsPerBar, {before.beat, after.beat});
    return putPair(document, after, width, beatsPerBar);
}

std::string copy(EventDocument& document, a3t::Event original, a3t::Event duplicate, int beatsPerBar)
{
    const auto* own = widthOf(document, original);
    if (own == nullptr)
        return {};
    return putPair(document, duplicate, *own, beatsPerBar);
}
} // namespace widthpair

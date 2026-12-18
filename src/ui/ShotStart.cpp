// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "ShotStart.h"

#include <cmath>

namespace shotstart
{
namespace
{
int startIndex(const EventDocument& document, int stem, double beat)
{
    const auto at = document.indexAt(stem, beat, a3t::EventType::setpos);
    if (at < 0 || document.events()[(size_t)at].type != a3t::EventType::setpos)
        return -1;
    return at;
}
} // namespace

const a3t::Event* startOf(const EventDocument& document, const a3t::Event& shot)
{
    const auto at = startIndex(document, shot.stem, shot.beat);
    return at < 0 ? nullptr : &document.events()[(size_t)at];
}

std::string follow(EventDocument& document, a3t::Event before, a3t::Event after)
{
    if (before.stem != after.stem || std::abs(before.beat - after.beat) <= EventDocument::slotTolerance)
        return {};
    const auto at = startIndex(document, before.stem, before.beat);
    if (at < 0)
        return {};
    if (document.indexAt(after.stem, after.beat, a3t::EventType::setpos) >= 0)
        return "another position holds the new beat";
    auto moved = document.events()[(size_t)at];
    moved.beat = after.beat;
    moved.origin = a3t::Origin::hand;
    return document.replaceEvent(at, moved).error;
}
} // namespace shotstart

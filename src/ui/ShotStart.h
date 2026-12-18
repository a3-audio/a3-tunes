// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "EventDocument.h"

#include <a3t/Events.h>

#include <string>

// A shot's start position (EDIT's 2 START POSITION, decided 2026-12-17): the stem's setpos at the shot's beat (one slot:
// EventDocument::slotTolerance). It moves with the shot; a position holds until the next one, so it outlives the shot
// and stays where it is on a length change, DUPLICATE and DELETE. The shots are taken by value: an edit moves the
// document's events.
namespace shotstart
{
// The setpos at the shot's beat; null when the shot has none.
const a3t::Event* startOf(const EventDocument&, const a3t::Event& shot);

// The shot moved from `before` to `after`: its start goes to the new beat. Refused (the reason returned, nothing
// changed) when another position holds that slot; empty when done or nothing to do.
std::string follow(EventDocument&, a3t::Event before, a3t::Event after);
} // namespace shotstart

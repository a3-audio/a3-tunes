// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "EventDocument.h"

#include <a3t/Events.h>

#include <string>

// A shot's own width (EDIT's WIDTH tile, decided 2026-12-18): a setwidth at the shot's beat and a resetwidth where the
// shot ends, so after the shot the stem falls back to its lane's live width (the engine's settings width). The file
// keeps its two width events; nothing in the format changes. The pair follows the shot when it moves, changes its
// length, is duplicated or deleted. A shot without a setwidth at its beat has no width of its own: the lane's holds.
// The callers group the edits into one undo step. The shots are taken by value: an edit moves the document's events,
// so a reference into it would not hold.
namespace widthpair
{
// The setwidth at the shot's beat; null when the shot has none.
const a3t::Event* widthOf(const EventDocument&, const a3t::Event& shot);

// The shot's width: the setwidth at its beat (the one there edited, a reset there replaced) and a resetwidth where it
// ends, unless a width event already holds that slot (the next event's width wins there). The edits return why the
// document refused one (empty: done); what was done before stays.
std::string set(EventDocument&, a3t::Event shot, double degrees, int beatsPerBar);

// The shot's pair taken out: its setwidth (a reset left in its place when another shot's pair ends there) and its
// reset (kept when another shot's pair ends there too). Nothing when the shot has no width of its own.
void clear(EventDocument&, a3t::Event shot, int beatsPerBar);

// The shot became `after` (moved, another length): its pair goes along, its width (and path) as it was.
std::string follow(EventDocument&, a3t::Event before, a3t::Event after, int beatsPerBar);

// DUPLICATE: the copy gets the original's width, when the original has one.
std::string copy(EventDocument&, a3t::Event original, a3t::Event duplicate, int beatsPerBar);
} // namespace widthpair

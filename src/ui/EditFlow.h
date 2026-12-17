// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <a3t/Events.h>
#include <juce_core/juce_core.h>

// The workflow row's steps and texts (mockup tunes-edit-workflow, 2026-12-17). Pure.
namespace editflow
{
// NEXT (`forward`) or PREV from the selected index among `count` events in the document's order; from none the first
// or the last; at an end it stays. -1 without events.
int step(int selected, int count, bool forward);
// "event 3 of 7"; without a selection "7 events" or "no events".
juce::String countText(int selected, int count);
// "bar 34.1": the bar and the beat in it, both counted from 1 (the event panel's).
juce::String barText(double beat, int beatsPerBar);
// Where the event's movement ends: a shot after its bars, a position or a width after its path's last point; without a
// path one bar on (what LISTEN EVENT loops).
double endBeat(const a3t::Event&, int beatsPerBar);
// DUPLICATE: the same event, a hand one, starting where the original ends.
a3t::Event duplicateOf(const a3t::Event&, int beatsPerBar);
} // namespace editflow

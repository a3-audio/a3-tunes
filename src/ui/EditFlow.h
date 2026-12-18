// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <a3t/Events.h>
#include <juce_core/juce_core.h>

#include <optional>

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
// path one bar on (LISTEN EVENT loops whole bars around it: listenLoop).
double endBeat(const a3t::Event&, int beatsPerBar);
// LISTEN EVENT's loop, in beats from the grid's first beat (a downbeat): from the bar line at or before the event's
// start, whole bars (at least one) until the event's end is in it (maintainer, 2026-12-18: a loop off the bar or
// shorter than a bar is "ultra annoying"). Kept to the track (`trackStart` to `trackEnd`): at its end the whole bars
// that still fit, or the rest of the track if not one does; none when the event starts after it.
struct BeatSpan
{
    double start = 0.0, end = 0.0;
};
std::optional<BeatSpan> listenLoop(double eventStart, double eventEnd, double trackStart, double trackEnd,
                                   int beatsPerBar);
// DUPLICATE: the same event, a hand one, starting where the original ends.
a3t::Event duplicateOf(const a3t::Event&, int beatsPerBar);
} // namespace editflow

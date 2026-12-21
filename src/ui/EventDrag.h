// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

#include <vector>

// The handles on an event's block in the 3D editor's lanes (maintainer, 2026-12-21: "grab it at the front and at the
// back to lengthen or shorten it, grab it at its body to move it"). Pure: where a press on a block lands, and what a
// drag of it makes of the event's start and length. The strip draws and previews, the window edits the document.
namespace eventdrag
{
// What a press on a block grabs: its start edge, its end edge, or the whole block.
enum class Zone
{
    none,
    start,
    body,
    end
};

// An edge's grip is this share of the block's height (the lane's: a finger's width on the rig's lanes) ...
constexpr float edgeOfHeight = 0.25f;
// ... and at most this share of the block's width, each: a short block keeps half its width as body, so it can
// always be moved; its edges shrink with it and never close over the body.
constexpr float edgeOfWidth = 0.25f;

// How wide each edge's grip is on `block`.
float edgeWidth(const juce::Rectangle<float>& block);
// The zone of `block` under `point`; none outside it. Without `resizable` (a position or width event: it runs until
// the next one, it has no length of its own) the whole block is body.
Zone zoneAt(const juce::Rectangle<float>& block, juce::Point<float> point, bool resizable);
// Where each edge's grip lies on `block` (empty without `resizable`), for drawing the handles.
juce::Rectangle<float> edgeArea(const juce::Rectangle<float>& block, Zone edge, bool resizable);
// The pointer over a zone: the edges resize left and right, the body is grabbed by the hand.
juce::MouseCursor::StandardCursorType cursorFor(Zone);

// An event's place in time: its first beat (from the grid's first) and, for a shot, its length in bars.
struct Span
{
    double beat = 0.0;
    double bars = 0.0;
    bool operator==(const Span& other) const { return beat == other.beat && bars == other.bars; }
    bool operator!=(const Span& other) const { return !(*this == other); }
};

// Where a drag may take a block: not before `firstBeat` (the grid's first beat, as + NEW), not past `lastBeat` (the
// track's end).
struct Limits
{
    double firstBeat = 0.0, lastBeat = 0.0;
    int beatsPerBar = 4;
};

// The span after dragging `zone` of `original` by `deltaBeats`. The body moves in whole beats, as the BEAT keys do
// (a free drag, `free`, by any amount), and never further out of the limits than it was. An edge moves its end of
// the shot only: the length steps through the LENGTH tile's detents (1/4 to 8 bars: a shot has no other length),
// the nearest to the pointer that stays within the limits; the other end stays. Only a shot (`shot`) has edges.
Span dragged(Span original, bool shot, Zone, double deltaBeats, bool free, const Limits&);

// The status line after a drag: "Moved to bar 12.2", "Length 2 bars, ends bar 14.1", "Starts bar 12.2, 2 bars".
juce::String doneText(Zone, Span, int beatsPerBar);
} // namespace eventdrag

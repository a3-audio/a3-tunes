// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
// The waveform strip's decisions, without a window: which tracks it shows, where an event sits
// in time, which marker a click hits, the peaks of a pixel column, the zoom.
#pragma once

#include <a3t/Attachments.h>
#include <a3t/Model.h>

#include <optional>
#include <utility>
#include <vector>

enum class StripMode
{
    stems,   // one row per stem: audio tracks 1..N-1
    original // one row: audio track 0
};

// A row's name: "Original" for audio track 0, "Stem N" for track N. Stems have no fixed function
// (decided 2026-11-29), so a3t.json's stem labels, which a pipeline wrote (low, tops, ...), are not
// shown; these are the titles the writer gives the Matroska tracks, which the reader does not expose.
juce::String rowName(int audioTrack);

// A shot marker's glyph as StemDeck draws it (EventMarkerLayout::glyphText, not linkable here):
// ">" orbit forward, "<" orbit reversed, "C" CROSS (ping), "R" rise, "S" scat; empty for other types.
juce::String shotGlyph(const a3t::Event&);

// "stems" or "original", for the status line.
juce::String modeName(StripMode);

constexpr double minStripSpanSeconds = 4.0, maxStripSpanSeconds = 120.0;

// The audio tracks the strip shows, top to bottom; empty when the file has none of them.
std::vector<int> rowsFor(StripMode, int audioTracks);

// The track time of a beat: counted from the grid's first beat, as StemDeck places its markers
// (EventMarkerLayout's eventSeconds). None without a usable grid (a3tadapter::gridFrom's checks).
std::optional<double> beatToSeconds(const a3t::A3tData&, double beat);

// The inverse: the beat (from the grid's first beat) at a track time; none without a usable grid.
std::optional<double> secondsToBeat(const a3t::A3tData&, double seconds);

// "bar.beat" at a track time, both counted from 1 at the grid's first beat (beatsPerBar from the
// grid, else 4); "-" without a usable grid.
juce::String barBeatText(const a3t::A3tData&, double seconds);

// "m:ss.mmm"; negative times read 0.
juce::String clockText(double seconds);

// The index of the event of `stem` nearest to `seconds`, within `toleranceSeconds`; -1 if none.
int eventAt(const std::vector<a3t::Event>& sortedEvents, const a3t::A3tData&, int stem, double seconds,
            double toleranceSeconds);

// Min and max (sample x 127) of `track` over waveform columns [firstColumn, endColumn); columns
// outside the track count as silence, so a range wholly outside gives {0, 0}.
std::pair<int, int> peakRange(const a3t::Waveform&, int track, long long firstColumn, long long endColumn);

// The span after a mouse-wheel step: up (positive) zooms in. Stays within the strip's limits.
double zoomedSpan(double spanSeconds, float wheelDelta);

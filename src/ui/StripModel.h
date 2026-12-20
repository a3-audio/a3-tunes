// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
// The waveform strip's decisions, without a window: which tracks it shows, where an event sits
// in time, which marker a click hits, the peaks of a pixel column, the zoom.
#pragma once

#include <EventMarkers.h>
#include <a3t/Attachments.h>
#include <a3t/Model.h>

#include <juce_graphics/juce_graphics.h>

namespace juce
{
struct MouseWheelDetails;
class ModifierKeys;
}

#include <memory>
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

// "stems" or "original", for the status line.
juce::String modeName(StripMode);

constexpr double minStripSpanSeconds = 4.0, maxStripSpanSeconds = 120.0;

// The audio tracks the strip shows, top to bottom; empty when the file has none of them.
std::vector<int> rowsFor(StripMode, int audioTracks);

// The track time of a beat: counted from the grid's first beat, as StemDeck places its markers
// (eventmarkers::eventSeconds). None without a usable grid (a3tadapter::gridFrom's checks).
std::optional<double> beatToSeconds(const a3t::A3tData&, double beat);

// The inverse: the beat (from the grid's first beat) at a track time; none without a usable grid.
std::optional<double> secondsToBeat(const a3t::A3tData&, double seconds);

// "bar.beat" at a track time, both counted from 1 at the grid's first beat (beatsPerBar from the
// grid, else 4); "-" without a usable grid.
juce::String barBeatText(const a3t::A3tData&, double seconds);

// "m:ss.mmm"; negative times read 0.
juce::String clockText(double seconds);

// An event as the strip draws it: a marker of the shared model (a3-analysis eventmarkers, which
// StemDeck draws too) and its times on the track.
struct StripMarker
{
    eventmarkers::Marker marker;
    bool shown = false;          // false: an unknown event type, or no usable grid
    double seconds = 0.0;        // the event's time
    double runEndSeconds = 0.0;  // where its run ends (marker.lengthBeats, cut at the track's end)
    double pathEndSeconds = 0.0; // where its path ends; `seconds` without one
};

// One marker per event, in the events' order, so a marker's index is its event's. A set event
// runs to its stem's next event of its kind, a shot its bars (eventmarkers::markersFrom's rule);
// an inactive event runs nothing, as the deck plays nothing of it. Runs once per load or edit, and
// REC edits on every recorded point: so the builder keeps its buffers, the model's position and
// width tables (about 0.28 MB each, made once) and the marker list (refilled in place).
class StripMarkerBuilder
{
public:
    StripMarkerBuilder();
    ~StripMarkerBuilder();

    const std::vector<StripMarker>& build(const std::vector<a3t::Event>&, const a3t::A3tData&, double trackSeconds);
    const std::vector<StripMarker>& markers() const { return list; }

    // The kept tables, for the test that they are kept.
    const a3tadapter::PositionTable* positionTable() const { return positions.get(); }
    const a3tadapter::WidthTable* widthTable() const { return widths.get(); }

private:
    std::unique_ptr<a3tadapter::PositionTable> positions;
    std::unique_ptr<a3tadapter::WidthTable> widths;
    std::vector<StripMarker> list;
};

// The shown event's block under (x, y), of any kind: Tunes edits them all, while
// eventmarkers::hitMarker (the deck's) finds shots only. The strip draws each event as a block from its
// start to its end (eventmarkers::blockRect), and eventmarkers::hitBlock decides, overlaps included;
// -1 if none. The index is the markers' (the events').
int markerAt(const std::vector<StripMarker>&, float x, float y, const eventmarkers::Window&);

// How long a marker's run is in bars of the grid (the chip's "4 bars"); 0 for a tick (no length) and
// without a usable grid.
double runBars(const a3t::A3tData&, const StripMarker&);

// The bars of the marker's run still to come at `playheadSeconds`, the bar the playhead is in included: the
// countdown the label under the playhead shows (the last bar reads 1). 0 when the playhead is not inside the
// run, for a tick and without a usable grid.
int barsLeft(const a3t::A3tData&, const StripMarker&, double playheadSeconds);

// The same countdown as "bars.beats" (the deck lanes' label): the bars still to come after the one the playhead is in,
// a dot, and that bar's beat counting 4 3 2 1 (a 2-bar run: 2, 1.4 ... 1.1, 0.4 ... 0.1; the bare bar count only at the
// run's very start). Empty when the playhead is not inside the run, for a tick and without a usable grid.
juce::String countdownText(const a3t::A3tData&, const StripMarker&, double playheadSeconds);

// The chip's text is small: this share of its block's height (maintainer, 2026-12-07: the events were
// "zu fett"), so the waveform stays the picture and the text is a label, not a headline.
constexpr float chipFontShare = 0.5f;
float chipFontHeight(float blockHeight);

// How much of the chip fits into `available` pixels from the block's left edge, after `padding`: the whole
// text, the glyph alone, or nothing. Text is dropped, never cut or let over the block's end.
enum class ChipFit { full, glyphOnly, none };
ChipFit chipFit(float fullWidth, float glyphWidth, float available, float padding);

// The dark pill behind a chip's text: from just left of the text to just right of it, the block's height, inside
// the block. `textWidth` is the drawn text's width from where it starts (block left + padding).
juce::Rectangle<float> chipBackingRect(const juce::Rectangle<float>& block, float textWidth, float padding);

// The NOW tag at a block's right end: a small chip, shares of the block's height.
juce::Rectangle<float> nowTagRect(const juce::Rectangle<float>& block);

// A bar number on the label strip: bar `bar` (from 1) starts at `seconds`.
struct BarLabel
{
    double seconds = 0.0;
    int bar = 1;
};

// The bars to number in [startSeconds, endSeconds]: every 1st, 2nd, 4th, 8th ... bar, the smallest step
// whose labels are at least `minSpacingSeconds` apart. Empty without a usable grid. Bars before the
// grid's first beat do not exist.
std::vector<BarLabel> barLabels(const a3t::A3tData&, double startSeconds, double endSeconds, double minSpacingSeconds);

// A flag on the label strip: a phrase's start (the section it opens) or a cue point.
struct StripFlag
{
    enum class Kind { section, cue } kind = Kind::cue;
    double seconds = 0.0;
    juce::String text;
    // A hot cue's own colour (the pad's); none: the kind's, the section green or the cue orange.
    std::optional<juce::Colour> colour;
    // A cue's marker text (CueFlag.h): the pad letter (A..) of a hot cue, "CUE" for a memory cue; its name apart.
    juce::String letter;
    juce::String name;
};

// The track's phrases and cues in time order, as flags: a phrase by its label, else its kind's name; a
// cue by its name, else a hot cue by its pad's letter (A..) and a memory cue "CUE".
std::vector<StripFlag> stripFlags(const a3t::A3tData&);
std::vector<StripFlag> stripFlags(const std::vector<a3t::Phrase>&, const std::vector<a3t::Cue>&);

// Min and max (sample x 127) of `track` over waveform columns [firstColumn, endColumn); columns
// outside the track count as silence, so a range wholly outside gives {0, 0}.
std::pair<int, int> peakRange(const a3t::Waveform&, int track, long long firstColumn, long long endColumn);
// The envelope of the columns [firstColumn, endColumn) of the whole track: the stems' together, as a stem set's
// stored waveform has them (track 0, the original, carries no peaks there); the one track a plain file has.
std::pair<int, int> mixedPeakRange(const a3t::Waveform&, long long firstColumn, long long endColumn);

// The one pixel column of a waveform view for the peak range [low, high] (sample x 127): `scale` is the pixels
// per sample unit, `centre` the lane's middle. Silence (low == high) is the zero line, one whole pixel row, not a
// gap, so a silent stem keeps its lane in every view.
juce::Rectangle<float> peakColumnRect(float x, float centre, float scale, int low, int high);

// The span after a mouse-wheel step: up (positive) zooms in. Stays within the strip's limits.
double zoomedSpan(double spanSeconds, float wheelDelta);
// The seconds a wheel event moves the lanes' view in time (positive: later), or nullopt when it is no scroll: with
// Ctrl held the wheel zooms (zoomedSpan) and never scrolls. Otherwise the wheel scrolls, by the larger of its two
// deltas: a mouse wheel or two fingers up and down (deltaY), a sideways swipe (deltaX); SHIFT changes nothing.
// The step is a share of the view's span.
// A view that follows the playhead, at the distance a hand scrolled it to (the wheel): its anchor is the time
// that stands where the playhead stands unscrolled. It stays within the track; recentre() follows the playhead again.
struct FollowingView
{
    double offset = 0.0; // seconds the anchor lies after the playhead
    double anchor(double playheadSeconds, double lengthSeconds) const;
    void scrollBy(double seconds, double playheadSeconds, double lengthSeconds);
    void recentre() { offset = 0.0; }
};

std::optional<double> wheelScrollSeconds(const juce::MouseWheelDetails&, const juce::ModifierKeys&, double spanSeconds);

// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "CueFlag.h"
#include "EventDrag.h"
#include "LoadedTrack.h"
#include "LoopBand.h"
#include "StripModel.h"

#include <EventMarkers.h>
#include <WaveformColumns.h>

#include <juce_gui_basics/juce_gui_basics.h>

#include <functional>
#include <memory>
#include <optional>

// The track's waveform rows around a fixed playhead: one row per stem with its event markers, or
// the original alone. The events come from the shared model (a3-analysis eventmarkers) and look as in
// the mockup (2026-12-06): a thin stem-coloured block per event, its left edge the event's start and its
// width the event's length, with a chip ("> ORBIT . 4 bars"); a pos, a shot and a width run each in a row
// of their lane. The part before the playhead is dimmed, the block under it carries NOW, and a label strip
// above the lanes numbers the bars and flags phrases and cues. (StemDeck draws the same model with its own,
// centred blocks.) A click seeks, a click on a block of any kind selects it, the wheel (two fingers up and down, or
// sideways) scrolls the view in time, Ctrl + wheel zooms. Reads the stored waveform (no
// decoding); a file without one says "no waveform" in every row.
class WaveformStrip : public juce::Component
{
public:
    WaveformStrip();

    // The track's events show until setEvents replaces them (the editor's document).
    void setTrack(std::shared_ptr<const LoadedTrack>);
    // Sorted as a3t sorts them; the selection stays if it is still in range.
    void setEvents(std::vector<a3t::Event>);
    // The track's cues, in place of those it came with (the window's live hot cues with the file's
    // other cues): a flag on the label strip, and a line through the lanes at the cue's time.
    void setCues(std::vector<a3t::Cue>);
    int flagCount() const { return (int)flags.size(); }
    // The x of every cue's line that lies in the view.
    std::vector<float> cueLinesShown() const;
    // The flag of every cue whose flag lies in view on the label strip (CueFlag.h), in the strip's coordinates.
    std::vector<juce::Rectangle<float>> cueFlagsShown() const;
    const std::vector<a3t::Event>& shownEvents() const { return events; }
    void setMode(StripMode);
    StripMode mode() const { return stripMode; }
    void setPlayheadSeconds(double);
    double playheadSeconds() const { return playhead; }
    void setSpanSeconds(double);
    double spanSeconds() const { return span; }
    void zoomBy(float wheelDelta);
    // The time at the view's centre: the playhead's, unless a hand scrolled the lanes (the wheel, a two-finger
    // swipe). The scrolled view keeps its distance to the playhead, so it still travels with it while playing; a
    // seek in the lanes or another track centres it on the playhead again. Within the track, either way.
    double viewCentreSeconds() const;
    // From the wave area's left edge to its right one; past the track's ends the view shows nothing of it.
    juce::Range<double> shownSeconds() const;
    // Moves the view by `seconds` (positive: later), not the playhead; nothing without a track.
    void scrollBy(double seconds);
    // The view centres on the playhead again (after a jump the hand did not make: a cue).
    void recentre();

    int selectedEvent() const { return selected; }
    // Event `index` carries a thumbs-up: its block is drawn with the green bar along its top edge.
    bool markedGood(int index) const { return index >= 0 && (size_t)index < events.size() && events[(size_t)index].good; }
    void setSelectedEvent(int index); // -1: none
    // The editor's stem (plan 11, Task 5.5): its markers are outlined; -1: none.
    int selectedStem() const { return highlightedStem; }
    void setSelectedStem(int stem);
    std::function<void(double seconds)> onSeek;
    std::function<void(int eventIndex)> onSelectEvent;
    // A press on a stem's lane (its name, or its wave beside the markers) chooses that stem; the
    // window hands it to the editor. Not in original mode, and not for a marker (its event's stem).
    std::function<void(int stem)> onSelectStem;

    // A press at a point of the strip: what mouseDown does, callable from a test.
    void clickAt(juce::Point<float>);

    // The handles on a block (EventDrag.h), where the window allows them (EDIT: canDragEvent). A press on a block
    // selects it as a click does and grabs its start edge, its end edge (a shot's) or its body; the drag shows the
    // block where it would go, the release hands the new span to onEventDragged and shows the events as they were
    // until the window gives new ones. Escape (cancelDrag) drops a drag; new events from the window end it too. One
    // drag at a time, held by the pointer that began it: X gives a touch twice (the touch, then its emulated mouse),
    // and the second press and its moves are not a second drag. ALT: the body moves freely, not in whole beats.
    std::function<bool(int eventIndex)> canDragEvent;
    std::function<void(int eventIndex, eventdrag::Zone, eventdrag::Span)> onEventDragged;
    // What mouseDown, mouseDrag and mouseUp do, callable from a test; `pointer` tells two hands apart.
    void pressAt(juce::Point<float>, juce::ModifierKeys = {}, int pointer = 0);
    void dragTo(juce::Point<float>, juce::ModifierKeys = {}, int pointer = 0);
    void releaseAt(juce::Point<float>, juce::ModifierKeys = {}, int pointer = 0);
    // Drops the drag under way, the events as they were; false when none was.
    bool cancelDrag();
    bool dragging() const { return grab.has_value(); }
    // What a press at `point` would grab: none off every block, or where the window allows no drag.
    eventdrag::Zone zoneAt(juce::Point<float>) const;
    // Where event `index`'s edge grip is drawn (the selected shot's, while drags are allowed); empty: not drawn.
    juce::Rectangle<float> handleArea(int index, eventdrag::Zone edge) const;

    // Geometry, for drawing and for the tests.
    int rowCount() const { return (int)rows.size(); }
    juce::String rowLabel(int row) const;
    juce::Rectangle<int> waveArea() const;
    juce::Rectangle<int> rowArea(int row) const;
    // The label strip above the lanes, the strip's full width (its left part is the name column);
    // empty in original mode, which has no events.
    juce::Rectangle<int> labelArea() const;
    // Event `index`'s block, in the strip's coordinates, cut at the wave area; empty if the event is not shown.
    juce::Rectangle<float> blockBounds(int index) const;
    // The PLAY page's deck lanes (mockup play-mirrored): an event's block fills its stem's lane, the track's
    // loops lie over every stem as a translucent blue. Off (EDIT): the blocks keep their rows, no loops.
    void setDeckLanes(bool);
    bool showsDeckLanes() const { return deckLanes; }
    // The name column at the left (on by default). Off (EDIT, mockup tunes-edit-3d): the waves take the whole
    // width, a lane is chosen by a tap on it, and each lane's left edge carries its stem's colour, lit on the
    // editor's stem.
    void setNameColumn(bool);
    bool nameColumn() const { return withNames; }
    // The edge mark of a lane's row (no name column), in the strip's coordinates; empty with the names.
    juce::Rectangle<int> laneEdge(int row) const;
    // The deck's loops as the window has them (LoopBand.h), in place of the file's.
    void setLoops(std::vector<ShownLoop>);
    const std::vector<ShownLoop>& loopsShown() const { return loops; }
    // Where each loop is drawn (deck lanes only), clipped to the waves.
    std::vector<juce::Rectangle<float>> loopAreas() const;
    // The bars still to come that event `index`'s label shows at the playhead (the label stays with the playhead
    // while the block runs under it); 0: no label there (not under the playhead, or covered by a block on top).
    int countdownShown(int index) const;
    // The deck lanes' look (setDeckLanes): where event `index`'s icon stands (the block's bottom-left corner, in its
    // lower third; ending ending at the playhead once it has taken it along), and the bar.beat countdown beside it. Empty: none.
    juce::Rectangle<float> laneChipBounds(int index) const;
    juce::String countdownTextShown(int index) const;
    juce::Rectangle<float> countdownBounds(int index) const;
    // Whether the blocks in view carry chips at all: not when too many are in view (StemDeck's rule).
    bool chipsShown() const;
    // Whether event `index`'s block draws a chip: the count rule allows it, it has room, and no block on top of
    // it in its row covers it (eventmarkers::visibleChips).
    bool chipShown(int index) const;
    // The bars the label strip numbers at the current zoom.
    std::vector<BarLabel> barLabelsShown() const;
    float xForSeconds(double seconds) const;
    // What the strip says instead of peaks, and where in a row; empty when it draws them.
    juce::String notice() const;
    juce::Rectangle<int> noticeArea(int row) const;

    void paint(juce::Graphics&) override;
    void resized() override;
    void mouseDown(const juce::MouseEvent&) override;
    void mouseDrag(const juce::MouseEvent&) override;
    void mouseUp(const juce::MouseEvent&) override;
    void mouseMove(const juce::MouseEvent&) override;
    void mouseWheelMove(const juce::MouseEvent&, const juce::MouseWheelDetails&) override;

private:
    // A block's rect in the marker window, filled out to its stem's lane on the deck lanes.
    std::optional<eventmarkers::Rect> laneRect(const eventmarkers::Marker&, std::optional<eventmarkers::Rect>,
                                               const eventmarkers::Window&) const;
    void paintLoops(juce::Graphics&) const;
    void rebuildRows();
    waveformColumns::Grid grid() const;
    // The wave area as the shared model sees it: x from the area's left, four lanes of a row each.
    eventmarkers::Window markerWindow() const;
    // The label strip's height in stems mode; 0 in original mode (no events, no strip).
    int labelHeight() const;
    void paintLabelStrip(juce::Graphics&) const;
    double secondsAtX(float x) const;
    // Where the playhead's line stands, in the strip's coordinates (off the waves when scrolled far enough).
    float playheadX() const;
    double trackSeconds() const;
    juce::Colour rowColour(int row) const;
    void paintLabels(juce::Graphics&) const;
    void chooseStemAt(float y);
    void paintPeaks(juce::Graphics&, int row) const;
    void paintMarkers(juce::Graphics&) const;
    void paintCueLines(juce::Graphics&) const;
    void rebuildFlags();
    std::vector<cueflag::Mark> cueMarks() const;
    std::vector<cueflag::Placed> placedFlags(const std::vector<cueflag::Mark>&) const;
    bool runsUnderPlayhead(int index) const;
    bool carriesLabel(int index) const;
    std::vector<eventmarkers::ChipVisibility> chipVisibility() const;

    // A drag of a block's handle (pressAt .. releaseAt): the event as it was, the events to go back to, and the span
    // the block is shown at now.
    struct Grab
    {
        int index = -1;
        eventdrag::Zone zone = eventdrag::Zone::none;
        int pointer = 0;
        double anchorBeat = 0.0;
        eventdrag::Span from, now;
        std::vector<a3t::Event> before;
    };
    std::optional<Grab> grab;
    void showEvents(std::vector<a3t::Event>); // setEvents without ending a drag
    int hitAt(juce::Point<float>) const;
    bool resizable(int index) const;
    std::optional<double> beatAtX(float x) const;
    eventdrag::Limits dragLimits() const;
    eventdrag::Span draggedTo(juce::Point<float>, juce::ModifierKeys) const;
    void previewGrab();
    void paintHandles(juce::Graphics&) const;

    std::shared_ptr<const LoadedTrack> track;
    StripMode stripMode = StripMode::stems;
    double playhead = 0.0;
    double span = 16.0;
    FollowingView view; // the view's centre, scrolled by hand or at the playhead
    int selected = -1;
    int highlightedStem = -1;
    bool deckLanes = false;
    int blockUnder(juce::Point<float>) const;
    bool withNames = true;

    // Built when the track or mode changes, so paint allocates nothing of its own.
    std::vector<int> rows;              // audio track per row
    std::vector<juce::String> rowNames; // label per row
    std::vector<a3t::Event> events;
    StripMarkerBuilder markers;         // per event; its buffers kept across setEvents
    std::vector<int> drawOrder;         // shown events, the longest run first: a shorter block lies over a longer
    std::vector<a3t::Phrase> phrases;   // the track's, for the flags
    std::vector<a3t::Cue> cues;
    std::vector<ShownLoop> loops; // the file's until the window gives its own
    std::vector<StripFlag> flags;       // the phrases and the cues

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(WaveformStrip)
};

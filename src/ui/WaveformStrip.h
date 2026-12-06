// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "LoadedTrack.h"
#include "StripModel.h"

#include <WaveformColumns.h>
#include <juce_gui_basics/juce_gui_basics.h>

#include <functional>
#include <memory>

// The track's waveform rows around a fixed playhead: one row per stem with its event markers, or
// the original alone. The markers come from the shared model (a3-analysis eventmarkers) and look as
// on the deck: a stem-coloured lettered block per event, a pos marker on its lane's top edge and a
// width marker on its bottom edge, each event's run a translucent band under them. A click seeks,
// a click on a marker of any kind selects it, the wheel zooms. Reads the stored waveform (no
// decoding); a file without one says "no waveform" in every row.
class WaveformStrip : public juce::Component
{
public:
    WaveformStrip();

    // The track's events show until setEvents replaces them (the editor's document).
    void setTrack(std::shared_ptr<const LoadedTrack>);
    // Sorted as a3t sorts them; the selection stays if it is still in range.
    void setEvents(std::vector<a3t::Event>);
    const std::vector<a3t::Event>& shownEvents() const { return events; }
    void setMode(StripMode);
    StripMode mode() const { return stripMode; }
    void setPlayheadSeconds(double);
    void setSpanSeconds(double);
    double spanSeconds() const { return span; }
    void zoomBy(float wheelDelta);

    int selectedEvent() const { return selected; }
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

    // Geometry, for drawing and for the tests.
    int rowCount() const { return (int)rows.size(); }
    juce::String rowLabel(int row) const;
    juce::Rectangle<int> waveArea() const;
    juce::Rectangle<int> rowArea(int row) const;
    float xForSeconds(double seconds) const;
    // What the strip says instead of peaks, and where in a row; empty when it draws them.
    juce::String notice() const;
    juce::Rectangle<int> noticeArea(int row) const;

    void paint(juce::Graphics&) override;
    void resized() override;
    void mouseDown(const juce::MouseEvent&) override;
    void mouseWheelMove(const juce::MouseEvent&, const juce::MouseWheelDetails&) override;

private:
    void rebuildRows();
    waveformColumns::Grid grid() const;
    // The wave area as the shared model sees it: x from the area's left, four lanes of a row each.
    eventmarkers::Window markerWindow() const;
    // Above the first row and below the last in stems mode, so the markers that straddle the outer
    // lane edges (Stem 1's pos, the last stem's width) show whole; 0 in original mode (no markers).
    int markerMargin() const;
    double secondsAtX(float x) const;
    double trackSeconds() const;
    juce::Colour rowColour(int row) const;
    void paintLabels(juce::Graphics&) const;
    void chooseStemAt(float y);
    void paintPeaks(juce::Graphics&, int row) const;
    void paintMarkers(juce::Graphics&) const;

    std::shared_ptr<const LoadedTrack> track;
    StripMode stripMode = StripMode::stems;
    double playhead = 0.0;
    double span = 16.0;
    int selected = -1;
    int highlightedStem = -1;

    // Built when the track or mode changes, so paint allocates nothing of its own.
    std::vector<int> rows;              // audio track per row
    std::vector<juce::String> rowNames; // label per row
    std::vector<a3t::Event> events;
    StripMarkerBuilder markers;         // per event; its buffers kept across setEvents

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(WaveformStrip)
};

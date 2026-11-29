// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "LoadedTrack.h"
#include "StripModel.h"

#include <WaveformColumns.h>
#include <juce_gui_basics/juce_gui_basics.h>

#include <functional>
#include <memory>

// The track's waveform rows around a fixed playhead: one row per stem with its event markers (a
// shot's with StemDeck's glyph; the selected event's path as a span up to its last point), or
// the original alone. A click seeks, a click on a marker selects it, the wheel zooms. Reads the
// stored waveform (no decoding); a file without one says "no waveform" in every row.
class WaveformStrip : public juce::Component
{
public:
    WaveformStrip();

    // The track's events show until setEvents replaces them (the editor's document).
    void setTrack(std::shared_ptr<const LoadedTrack>);
    // Sorted as a3t sorts them; the selection stays if it is still in range.
    void setEvents(std::vector<a3t::Event>);
    void setMode(StripMode);
    StripMode mode() const { return stripMode; }
    void setPlayheadSeconds(double);
    void setSpanSeconds(double);
    double spanSeconds() const { return span; }
    void zoomBy(float wheelDelta);

    int selectedEvent() const { return selected; }
    void setSelectedEvent(int index); // -1: none
    std::function<void(double seconds)> onSeek;
    std::function<void(int eventIndex)> onSelectEvent;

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
    double secondsAtX(float x) const;
    int rowAt(float y) const;
    juce::Colour rowColour(int row) const;
    void paintLabels(juce::Graphics&) const;
    void paintPeaks(juce::Graphics&, int row) const;
    void paintMarkers(juce::Graphics&, int row) const;
    void paintPathSpan(juce::Graphics&, int row) const;

    std::shared_ptr<const LoadedTrack> track;
    StripMode stripMode = StripMode::stems;
    double playhead = 0.0;
    double span = 16.0;
    int selected = -1;

    // Built when the track or mode changes, so paint allocates nothing of its own.
    std::vector<int> rows;              // audio track per row
    std::vector<juce::String> rowNames; // label per row
    std::vector<a3t::Event> events;
    std::vector<double> eventSeconds;   // per event; NaN without a grid

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(WaveformStrip)
};

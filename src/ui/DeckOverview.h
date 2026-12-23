// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "CueFlag.h"
#include "LoadedTrack.h"
#include "LoopBand.h"

#include <juce_gui_basics/juce_gui_basics.h>

#include <functional>
#include <memory>
#include <optional>
#include <vector>

// A deck's whole track in one slim well under its zoomed strip, as a CDJ shows it: the track's
// waveform (the original's, from the stored one: no decoding) across the full width, the part
// already played dimmed, the playhead as a line in a dark seat, a light frame round the part the lanes show, and
// each cue's marker (CueFlag.h: its line, its flag with the pad letter in the cue's colour). A click
// seeks there. Everything is a share of its own size.
class DeckOverview : public juce::Component
{
public:
    void setTrack(std::shared_ptr<const LoadedTrack>);
    void setPlayheadSeconds(double);
    double playheadSeconds() const { return playhead; }
    // The track's cues as the window shows them (hot pads merged into the file's).
    void setCues(std::vector<a3t::Cue>);

    // The track's length; 0 without one.
    double lengthSeconds() const { return length; }
    // Where a time is, from the left edge, and the time at an x; held inside the track.
    float xForSeconds(double seconds) const;
    double secondsAtX(float x) const;
    // The deck's loops (LoopBand.h): a band along the top between each loop's edges.
    void setLoops(std::vector<ShownLoop>);
    const std::vector<ShownLoop>& loopsShown() const { return loops; }
    // Where each loop is drawn: from its in to its out, the overview's height.
    std::vector<juce::Rectangle<float>> loopAreas() const;
    // The x of each cue's tick.
    std::vector<float> cueTicks() const;
    // Each cue's flag (CueFlag.h), in time order.
    std::vector<juce::Rectangle<float>> cueFlags() const;
    // The end warning's edge (DeckTime.h), lit or not: whoever makes it blink gives the phase.
    void setEndEdge(bool lit);
    bool endEdgeLit() const { return endEdge; }
    // The part of the track the deck's lanes show, for the frame round it; none: no frame.
    void setShownPart(std::optional<juce::Range<double>> seconds);
    // Where that frame is, held inside the track; empty: not drawn.
    juce::Rectangle<float> shownPartArea() const;
    // What it says instead of a waveform; empty when it draws one.
    juce::String notice() const;

    // A press at a point: what mouseDown does, callable from a test.
    void clickAt(juce::Point<float>);
    std::function<void(double seconds)> onSeek;

    void paint(juce::Graphics&) override;
    void mouseDown(const juce::MouseEvent&) override;

private:
    void paintTrack(juce::Graphics&) const;
    void paintPeaks(juce::Graphics&) const;
    void paintShownPart(juce::Graphics&) const;
    void paintPlayhead(juce::Graphics&) const;
    void paintCues(juce::Graphics&) const;
    std::vector<cueflag::Mark> cueMarks() const;
    std::vector<cueflag::Placed> placedFlags(const std::vector<cueflag::Mark>&) const;

    std::shared_ptr<const LoadedTrack> track;
    double length = 0.0;
    double playhead = 0.0;
    std::optional<juce::Range<double>> shownPart;
    bool endEdge = false;
    std::vector<a3t::Cue> cues;
    std::vector<ShownLoop> loops;
    void paintLoops(juce::Graphics&) const;
};

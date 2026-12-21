// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "BeatGridEdit.h"
#include "LoadedTrack.h"
#include "StripModel.h"

#include <juce_gui_basics/juce_gui_basics.h>

#include <functional>
#include <memory>
#include <vector>

// The GRID page's big zoomed waveform (mockup tunes-pages-stem-grid-cue): the track's mixed waveform (its stems
// together, from the stored waveform: no decoding) around a fixed playhead, the edited grid's beat lines over it,
// bar lines stronger and numbered along the top. A click seeks; the wheel (two fingers up and
// down, or sideways) scrolls in time, Ctrl + wheel zooms (wheelScrollSeconds). Every size a share of its own.
class GridView : public juce::Component
{
public:
    // Where the playhead stands, as a share of the width (the mockup's).
    static constexpr float playheadShare = 0.36f;

    void setTrack(std::shared_ptr<const LoadedTrack>);
    // The grid drawn; null: none. The edit must outlive the view or be replaced first.
    void setGrid(const BeatGridEdit*);
    // The grid changed: draw it again.
    void gridChanged() { repaint(); }
    void setPlayheadSeconds(double);
    double playheadSeconds() const { return playhead; }
    void setSpanSeconds(double);
    double spanSeconds() const { return span; }
    // The time at the playhead's place in the view: the playhead's, unless the wheel scrolled it (FollowingView).
    double viewAnchorSeconds() const;
    // The time at the left edge, and the view's mapping.
    double startSeconds() const { return viewAnchorSeconds() - span * (double)playheadShare; }
    float xForSeconds(double) const;
    double secondsAtX(float) const;
    // The x of every bar line and every other beat line in the view.
    std::vector<float> barLinesShown() const;
    std::vector<float> beatLinesShown() const;

    // The view centres on the playhead again (after a jump the hand did not make: a cue).
    void recentre();
    void clickAt(juce::Point<float>);
    std::function<void(double seconds)> onSeek;

    void paint(juce::Graphics&) override;
    void mouseDown(const juce::MouseEvent&) override;
    void mouseWheelMove(const juce::MouseEvent&, const juce::MouseWheelDetails&) override;

private:
    void collectLines() const;
    void paintPeaks(juce::Graphics&, juce::Rectangle<int> area) const;

    std::shared_ptr<const LoadedTrack> track;
    const BeatGridEdit* grid = nullptr;
    double playhead = 0.0;
    double span = 16.0;
    FollowingView view;
    double trackSeconds() const;
    mutable std::vector<beatgrid::Line> lines; // kept, so paint allocates nothing once it has grown
};

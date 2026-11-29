// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <StemViewer.h>
#include <a3t/Events.h>
#include <a3t/Model.h>
#include <juce_gui_basics/juce_gui_basics.h>

#include <functional>
#include <optional>
#include <vector>

// Each stem's pose at the playhead: a3t::poseAt over the events, from the format's default (as
// StemDeck's stem home without settings: front, level, 60 degrees wide). One per stem of the file.
std::vector<a3t::StemPose> stemPosesAt(const std::vector<a3t::Event>& sortedEvents, int stemCount, double beat);

// All stems of the track at the playhead in one sphere, seen from the top, the side or tilted, with
// the view tabs above it. The top view is StemDeck's (a3-library's StemViewer: front up, left left,
// the rim the horizon, straight up the middle); the selected stem is ringed and shows its L and R
// as StemViewer draws them; the selected event's path is a dashed trail. With REC armed a press and
// drag in the sphere is the blob: its direction goes out through onBlob (SphereRec records it).
// Without REC the sphere only shows.
class SphereView : public juce::Component
{
public:
    enum class View
    {
        top,
        side, // seen from the right: front to the right, up up
        tilt  // from behind and above
    };

    struct Direction
    {
        double azimuth = 0.0, elevation = 0.0;
    };

    enum class Blob
    {
        down,
        move,
        up
    };

    SphereView();

    // Stem i (colour palette::stem(i)) at poses[i]; repaints only on a change.
    void setPoses(std::vector<a3t::StemPose>);
    void setSelectedStem(int stem); // -1: none
    int selectedStemShown() const { return selectedStem; }
    void setTrail(std::vector<Direction>);
    void setView(View);
    View view() const { return shownView; }
    // What a tab press does, callable from a test.
    void pressView(View);

    // Where a direction is drawn in the current view, in this component.
    juce::Point<float> pointOf(double azimuth, double elevation) const;
    juce::Rectangle<float> sphereArea() const;
    // The direction drawn at `point` (outside the rim: on it). The top view shows the upper half; in
    // the side and tilt views the blob stays on the half (near or far) the selected stem is on.
    Direction directionAt(juce::Point<float>) const;

    void setRecArmed(bool);
    bool recArmed() const { return armed; }
    // What the mouse does in the sphere, callable from a test: with REC armed, onBlob hears it.
    void dragBlob(Blob, juce::Point<float>);
    std::function<void(Blob, Direction)> onBlob;

    void mouseDown(const juce::MouseEvent&) override;
    void mouseDrag(const juce::MouseEvent&) override;
    void mouseUp(const juce::MouseEvent&) override;

    void paint(juce::Graphics&) override;
    void resized() override;

private:
    struct Projected
    {
        juce::Point<float> point;
        float depth; // towards the viewer; below 0 is the far side
    };

    Projected project(double azimuth, double elevation) const;
    float radius() const;
    void paintGrid(juce::Graphics&) const;
    void paintTrail(juce::Graphics&) const;
    void paintStem(juce::Graphics&, int stem) const;
    void paintBlob(juce::Graphics&) const;
    bool nearSideOfSelected() const;
    void showTabs();

    std::vector<a3t::StemPose> poses;
    std::vector<Direction> trail;
    int selectedStem = -1;
    View shownView = View::top;
    bool armed = false;
    std::optional<juce::Point<float>> blob; // while a REC press is held
    juce::TextButton tabs[3];
    // StemDeck's top view as geometry: sized to the sphere square, never shown.
    StemViewer topView;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(SphereView)
};

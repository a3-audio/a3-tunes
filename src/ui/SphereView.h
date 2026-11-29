// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <StemViewer.h>
#include <a3t/Events.h>
#include <a3t/Model.h>
#include <juce_gui_basics/juce_gui_basics.h>

#include <vector>

// Each stem's pose at the playhead: a3t::poseAt over the events, from the format's default (as
// StemDeck's stem home without settings: front, level, 60 degrees wide). One per stem of the file.
std::vector<a3t::StemPose> stemPosesAt(const std::vector<a3t::Event>& sortedEvents, int stemCount, double beat);

// All stems of the track at the playhead in one sphere, seen from the top, the side or tilted, with
// the view tabs above it. The top view is StemDeck's (a3-library's StemViewer: front up, left left,
// the rim the horizon, straight up the middle); the selected stem is ringed and shows its L and R
// as StemViewer draws them; the selected event's path is a dashed trail. Shows only: no editing
// in 6a (3D REC comes with plan 6b).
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
    void showTabs();

    std::vector<a3t::StemPose> poses;
    std::vector<Direction> trail;
    int selectedStem = -1;
    View shownView = View::top;
    juce::TextButton tabs[3];
    // StemDeck's top view as geometry: sized to the sphere square, never shown.
    StemViewer topView;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(SphereView)
};

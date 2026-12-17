// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "DeskLook.h"
#include "DoubleTap.h"
#include "EditPage.h"

#include <SphereView.h>
#include <juce_gui_basics/juce_gui_basics.h>

#include <functional>
#include <vector>

// The workflow row's second tile, 2 START POSITION (mockup tunes-edit-workflow, 2026-12-17): a small sphere seen from
// above (the editor's SphereView: the stems where they sit, the selected one at its start), AZIMUTH and ELEVATION pots
// beside it (no REC PATH key, 2026-12-17: 3D REC is armed with the page). A press and drag in the small sphere, or a
// pot, sets where the selected event starts; each gesture is one undo step; a double-tap on a pot resets it to 0. It
// shows what it is told; the window decides what a change does (for a shot: the position at its beat).
class StartTile : public juce::Component
{
public:
    enum class Gesture
    {
        begin,
        end
    };

    struct Shown
    {
        std::vector<StemDirection> directions; // every stem, the selected one at the start shown
        int stem = 0;
        double azimuth = 0.0, elevation = 0.0;
        juce::Colour accent;
        bool editable = false; // a position or a shot is selected: the pad and the pots set its start
    };

    explicit StartTile(const EditorStyle&); // the style outlives the tile
    ~StartTile() override;

    void setKeys(const editpage::Keys&);
    void show(const Shown&);

    SphereView& pad() { return sphere; }
    ResetPot& azimuthPot() { return azimuthSlider; }
    ResetPot& elevationPot() { return elevationSlider; }
    juce::String azimuthText() const { return azimuthValue.getText(); }
    juce::String elevationText() const { return elevationValue.getText(); }

    // A pot turned or the pad dragged: the new start (azimuth, elevation in degrees).
    std::function<void(double azimuth, double elevation)> onStart;
    // A drag's begin and end around its onStart calls (one undo step).
    std::function<void(Gesture)> onGesture;

    void paint(juce::Graphics&) override;
    void resized() override;

private:
    void setUpPot(juce::Slider&, juce::Label& name, juce::Label& value, const juce::String& word, const juce::String& tip,
                  double low, double high);

    editpage::Keys keys;
    desk::KnobLook knobLook;   // before the pots that use it: it goes last
    Shown last;
    SphereView sphere;
    ResetPot azimuthSlider, elevationSlider;
    juce::Label azimuthName, elevationName, azimuthValue, elevationValue;

    JUCE_DECLARE_NON_COPYABLE(StartTile)
};

// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "DeskLook.h"
#include "DoubleTap.h"
#include "EditPage.h"

#include <juce_gui_basics/juce_gui_basics.h>

#include <functional>

// The workflow row's second tile, 2 START POSITION (mockup tunes-edit-workflow, 2026-12-17), half high over 3 LENGTH
// (feedback 2026-12-18): the AZIMUTH and ELEVATION pots side by side (no REC PATH key, 2026-12-17: 3D REC is armed with
// the page; no small sphere, 2026-12-18: the three viewers under the lanes show the stems). A pot sets where the
// selected event starts; each turn is one undo step; a double-tap on a pot resets it to 0. It shows what it is told;
// the window decides what a change does (for a shot: the position at its beat).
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
        int stem = 0;
        double azimuth = 0.0, elevation = 0.0;
        juce::Colour accent;
        bool editable = false; // a position or a shot is selected: the pots set its start
    };

    StartTile();
    ~StartTile() override;

    void setKeys(const editpage::Keys&);
    void show(const Shown&);

    ResetPot& azimuthPot() { return azimuthSlider; }
    ResetPot& elevationPot() { return elevationSlider; }
    juce::String azimuthText() const { return azimuthValue.getText(); }
    juce::String elevationText() const { return elevationValue.getText(); }

    // A pot turned: the new start (azimuth, elevation in degrees).
    std::function<void(double azimuth, double elevation)> onStart;
    // A turn's begin and end around its onStart calls (one undo step).
    std::function<void(Gesture)> onGesture;

    void paint(juce::Graphics&) override;
    void resized() override;

private:
    void setUpPot(juce::Slider&, juce::Label& name, juce::Label& value, const juce::String& word, const juce::String& tip,
                  double low, double high);

    editpage::Keys keys;
    desk::KnobLook knobLook;   // before the pots that use it: it goes last
    Shown last;
    ResetPot azimuthSlider, elevationSlider;
    juce::Label azimuthName, elevationName, azimuthValue, elevationValue;

    JUCE_DECLARE_NON_COPYABLE(StartTile)
};

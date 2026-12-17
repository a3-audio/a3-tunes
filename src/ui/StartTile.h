// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "DeskLook.h"
#include "EditPage.h"

#include <SphereView.h>
#include <juce_gui_basics/juce_gui_basics.h>

#include <functional>
#include <vector>

// The workflow row's second tile, 2 START POSITION (mockup tunes-edit-workflow, 2026-12-17): a small sphere seen from
// above (the editor's SphereView: the stems where they sit, the selected one at its start), AZIMUTH and ELEVATION pots
// beside it, and REC PATH under them (arms 3D REC: a drag in the big sphere while playing records the path). A press
// and drag in the small sphere, or a pot, sets where the selected position starts; each gesture is one undo step. It
// shows what it is told; the window decides what a change does.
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
        bool editable = false; // a position is selected: the pad and the pots set its start
        bool canRec = false, recArmed = false;
    };

    explicit StartTile(const EditorStyle&); // the style outlives the tile
    ~StartTile() override;

    void setKeys(const editpage::Keys&);
    void show(const Shown&);

    SphereView& pad() { return sphere; }
    juce::Slider& azimuthPot() { return azimuthSlider; }
    juce::Slider& elevationPot() { return elevationSlider; }
    juce::TextButton& recKey() { return recButton; }
    juce::String azimuthText() const { return azimuthValue.getText(); }
    juce::String elevationText() const { return elevationValue.getText(); }

    // A pot turned or the pad dragged: the new start (azimuth, elevation in degrees).
    std::function<void(double azimuth, double elevation)> onStart;
    // A drag's begin and end around its onStart calls (one undo step).
    std::function<void(Gesture)> onGesture;
    std::function<void()> onRec;

    void paint(juce::Graphics&) override;
    void resized() override;

private:
    void setUpPot(juce::Slider&, juce::Label& name, juce::Label& value, const juce::String& word, const juce::String& tip,
                  double low, double high);

    editpage::Keys keys;
    editpage::KeyLook keyLook; // before the keys that use it: it goes last
    desk::KnobLook knobLook;   // before the pots that use it: it goes last
    Shown last;
    SphereView sphere;
    juce::Slider azimuthSlider, elevationSlider;
    juce::Label azimuthName, elevationName, azimuthValue, elevationValue;
    juce::TextButton recButton{juce::String::fromUTF8("\xe2\x97\x8f REC PATH")};

    JUCE_DECLARE_NON_COPYABLE(StartTile)
};

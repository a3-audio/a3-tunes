// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "DeskLook.h"
#include "DoubleTap.h"
#include "EditPage.h"

#include <juce_gui_basics/juce_gui_basics.h>

#include <functional>

// The workflow row's WIDTH, between 6 and 7 (decided 2026-12-18): one pot, the selected shot's own width in degrees
// (0 to 360, as the lanes' W pots and the format's setwidth). While the shot has none the tile shows LANE and the
// lane's live width, which the stem falls back to after the shot; a double-tap goes back to LANE. It shows what it is
// told; the window decides what a turn writes (a setwidth at the shot's start, a resetwidth at its end).
class WidthTile : public juce::Component
{
public:
    enum class Gesture
    {
        begin,
        end
    };

    struct Shown
    {
        double degrees = 60.0;
        bool own = false;   // the shot's own width; false: the lane's
        juce::String foot;  // "to bar 5.1", or the lane's note
        juce::Colour accent; // the editor's stem
        bool enabled = false;
    };

    // The badge's sign: the badges are each tile's own literal and 7 is NEXT's, so WIDTH carries a letter, as HOTCUES
    // carries a sign.
    static constexpr const char* badge = "W";
    static constexpr const char* name = "WIDTH";
    // What the value says: "90°", or "LANE 60°".
    static juce::String valueTextFor(const Shown&);
    // The widest value the label is sized for.
    static juce::String widestValue();

    WidthTile();
    ~WidthTile() override;

    void setKeys(const editpage::Keys&);
    void show(const Shown&);

    ResetPot& pot() { return widthPot; }
    juce::String valueText() const { return value.getText(); }
    juce::String footText() const { return last.foot; }
    juce::Rectangle<int> valueArea() const { return value.getBounds(); }
    juce::Font valueFont() const { return value.getFont(); }

    // A turn: the shot's width in degrees.
    std::function<void(double degrees)> onWidth;
    // A double-tap: the shot's own width gone, the lane's holds.
    std::function<void()> onLane;
    // A turn's begin and end around its onWidth calls (one undo step).
    std::function<void(Gesture)> onGesture;

    void paint(juce::Graphics&) override;
    void resized() override;

private:
    editpage::Keys keys;
    desk::KnobLook knobLook; // before the pot that uses it: it goes last
    Shown last;
    ResetPot widthPot;
    juce::Label value;

    JUCE_DECLARE_NON_COPYABLE(WidthTile)
};

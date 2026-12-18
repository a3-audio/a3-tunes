// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "DeskLook.h"
#include "DoubleTap.h"
#include "EditPage.h"

#include <juce_gui_basics/juce_gui_basics.h>

#include <functional>
#include <vector>

// The workflow row's 3 LENGTH (feedback 2026-12-18): half high, under 2 START POSITION. One pot whose detents are the
// lengths 1/4 to 8 bars, shortest first, the length in force beside it ("4 BARS") and the foot saying where the shot
// ends; a double-tap gives the default, 4 bars. Like the shot's other tiles it shows the selected shot's length, or
// (`isNew`) the next new shot's, its name then saying (NEW). It shows what it is told; the window decides what a turn
// changes.
class LengthTile : public juce::Component
{
public:
    struct Shown
    {
        double bars = 4.0;
        juce::String foot;  // "ends bar 42.1"
        juce::Colour accent; // the editor's stem: the pot's arc, the value
        bool isNew = false;
        bool enabled = false;
    };

    LengthTile();
    ~LengthTile() override;

    // The lengths the pot steps through, shortest first (1/4 to 8 bars).
    static std::vector<double> presets();
    static constexpr double defaultBars = 4.0;

    void setKeys(const editpage::Keys&);
    void show(const Shown&);

    ResetPot& pot() { return lengthPot; }
    juce::String lengthText() const { return value.getText(); }
    juce::String footText() const { return last.foot; }
    juce::String caption() const; // "LENGTH", or "LENGTH (NEW)" for the defaults

    // A detent reached or a double-tap: the length in bars.
    std::function<void(double bars)> onBars;

    void paint(juce::Graphics&) override;
    void resized() override;

private:
    editpage::Keys keys;
    desk::KnobLook knobLook; // before the pot that uses it: it goes last
    Shown last;
    ResetPot lengthPot;
    juce::Label value;

    JUCE_DECLARE_NON_COPYABLE(LengthTile)
};

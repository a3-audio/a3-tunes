// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

// The S|O slide switch in a deck's title on LIVE (mockup play-mirrored, 2026-12-09; in the title since D6): STEMS at
// the left, ORIGINAL at the right, the knob in the channel's colour on the side that plays. Toggled on: ORIGINAL. A
// click asks for the other side; the window decides and shows it (setToggleState). Sizes are shares of its bounds.
class ModeSwitch : public juce::Button
{
public:
    explicit ModeSwitch(juce::Colour channel);

    // The pill's rect inside the bounds (its height a share of the width, centred).
    juce::Rectangle<float> pillArea() const;

    void paintButton(juce::Graphics&, bool highlighted, bool down) override;

private:
    juce::Colour channel;
};

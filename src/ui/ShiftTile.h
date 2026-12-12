// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "ShiftState.h"

#include <juce_gui_basics/juce_gui_basics.h>

// A deck's SHIFT tile under its mixer's filter (mockup play-tiles, 2026-12-12): the one SHIFT key, the one key
// size, in the middle of its tile. A tap arms the deck's ShiftState (a latch); the key is lit while it is armed.
class ShiftTile : public juce::Component
{
public:
    ShiftTile();

    juce::TextButton& key() { return shiftKey; }
    ShiftState& state() { return latch; }
    void setKeySize(int width, int height);

    void paint(juce::Graphics&) override;
    void resized() override;

private:
    ShiftState latch;
    juce::TextButton shiftKey{"SHIFT"};
    int keyWidth = 0, keyHeight = 0;
};

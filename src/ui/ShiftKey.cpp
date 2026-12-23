// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "ShiftKey.h"

#include "Palette.h"

ShiftKey::ShiftKey() : juce::TextButton("SHIFT")
{
    setClickingTogglesState(false); // the latch is the state; its changes light the key
    setWantsKeyboardFocus(false);
    setTooltip("SHIFT: tap, then a hot cue key deletes that cue, a tap on a 3D event deletes it, a 3D event key "
               "fires now, not at the next bar, and LOOP, IN and OUT are the beat loop, half and "
               "double (the keyboard's Shift works as well)");
    setColour(juce::TextButton::buttonColourId, palette::key);
    setColour(juce::TextButton::buttonOnColourId, palette::lit);
    setColour(juce::TextButton::textColourOffId, palette::text);
    setColour(juce::TextButton::textColourOnId, palette::background);
    onClick = [this] { latch.toggle(); };
    latch.onChange = [this](bool latched) { setToggleState(latched, juce::dontSendNotification); };
}

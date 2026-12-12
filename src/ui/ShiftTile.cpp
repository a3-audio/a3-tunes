// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "ShiftTile.h"

#include "Palette.h"

ShiftTile::ShiftTile()
{
    shiftKey.setClickingTogglesState(false); // the latch is the state; its changes light the key
    shiftKey.setWantsKeyboardFocus(false);
    shiftKey.setTooltip("SHIFT: tap, then a hot cue key deletes that cue or a 3D event key fires now, not at the "
                        "next bar (the keyboard's Shift works as well)");
    shiftKey.setColour(juce::TextButton::buttonColourId, palette::key);
    shiftKey.setColour(juce::TextButton::buttonOnColourId, palette::selected);
    shiftKey.setColour(juce::TextButton::textColourOffId, palette::textDim);
    shiftKey.setColour(juce::TextButton::textColourOnId, palette::background);
    shiftKey.onClick = [this] { latch.toggle(); };
    latch.onChange = [this](bool latched) { shiftKey.setToggleState(latched, juce::dontSendNotification); };
    addAndMakeVisible(shiftKey);
}

void ShiftTile::setKeySize(int width, int height)
{
    keyWidth = width;
    keyHeight = height;
    resized();
}

void ShiftTile::paint(juce::Graphics& g)
{
    const auto bounds = getLocalBounds().toFloat();
    const auto corner = (float)(getHeight() - keyHeight) * 0.5f;
    g.setColour(palette::panel);
    g.fillRoundedRectangle(bounds, corner);
    g.setColour(palette::outline);
    g.drawRoundedRectangle(bounds.reduced(0.5f), corner, 1.0f);
}

void ShiftTile::resized()
{
    shiftKey.setBounds(getLocalBounds().withSizeKeepingCentre(std::min(keyWidth, getWidth()), std::min(keyHeight, getHeight())));
}

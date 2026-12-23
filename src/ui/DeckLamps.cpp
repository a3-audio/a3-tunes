// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "DeckLamps.h"

#include "Palette.h"
#include "TunesLook.h"

namespace
{
void colourKey(juce::TextButton& key, juce::Colour colour)
{
    key.setColour(juce::TextButton::buttonOnColourId, colour);
    key.setColour(juce::TextButton::textColourOnId, palette::background);
    key.setColour(juce::TextButton::textColourOffId, colour);
}

void light(juce::TextButton& key, cuelight::CueLight lamp, bool beatOn)
{
    using cuelight::CueLight;
    key.setToggleState(lamp != CueLight::off, juce::dontSendNotification);
    if (key.getProperties().set(TunesLook::blinkDark, lamp == CueLight::blink && !beatOn))
        key.repaint();
}
} // namespace

void decklamps::setUp(juce::TextButton& play, juce::TextButton& cue)
{
    colourKey(play, palette::play);
    colourKey(cue, palette::cue);
}

void decklamps::show(const DeckLamps& lamps, juce::TextButton& play, juce::TextButton& cue)
{
    light(play, lamps.play, lamps.beatOn);
    light(cue, lamps.cue, lamps.beatOn);
}

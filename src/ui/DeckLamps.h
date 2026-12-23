// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "DeckTime.h"

#include <CueLight.h>

#include <juce_gui_basics/juce_gui_basics.h>

// What a deck's keys show, for every pair of PLAY and CUE keys on the screen alike (and a controller's LEDs later).
// PLAY is green and CUE orange on both decks: what they say is the transport's, not whose deck it is (2026-12-23).
struct DeckLamps
{
    cuelight::CueLight play = cuelight::CueLight::off;
    cuelight::CueLight cue = cuelight::CueLight::off;
    bool beatOn = true; // the lit half of a blink
    bool loadLocked = false; // a load would be refused now (LoadLock.h)
    decktime::Warning end = decktime::Warning::none;

    bool endBlinks() const { return end == decktime::Warning::blink; }
    bool operator==(const DeckLamps& other) const
    {
        return play == other.play && cue == other.cue && beatOn == other.beatOn && loadLocked == other.loadLocked
               && end == other.end;
    }
};

namespace decklamps
{
// The two keys' colours, once.
void setUp(juce::TextButton& play, juce::TextButton& cue);
// Lit, dark or in the dark half of the blink (TunesLook::blinkDark); repaints only what changed.
void show(const DeckLamps&, juce::TextButton& play, juce::TextButton& cue);
} // namespace decklamps

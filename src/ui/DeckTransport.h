// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "DeckEngine.h"

#include <cstdint>

// The transport the window's controls work on: the selected deck of a DeckEngine (A at start), in
// the frames A3 Tunes counts (44.1 kHz, the file's rate; LoadedTrack's editorSampleRate). A seek is
// the player's raw setPosition, never the quantized jumpTo. The 3D switch is the listener's: it is
// set on both decks. Message thread.
class DeckTransport
{
public:
    explicit DeckTransport(DeckEngine&);

    void select(int deck);
    int selected() const { return chosen; }
    DeckHost& deck() { return decks.deck(chosen); }
    const DeckHost& deck() const { return decks.deck(chosen); }

    void play();
    void pause();
    bool playing() const;
    // Clamped to the set; every seek is counted (seekCount), as the deck's one-shots need.
    void seekFrames(juce::int64);
    juce::int64 positionFrames() const;
    juce::int64 lengthFrames() const;
    // The player to `seconds`, on its frame (not a frame short of it): what seekFrames does for a frame count.
    static void seekPlayerToSeconds(StemDeckPlayer&, double seconds);
    std::uint32_t seekCount() const;
    // The files the deck plays from: its stems, or 1 for an original.
    int sourceCount() const;

    void setPreviewOn(bool on);
    bool previewOn() const;
    // Whether 3D applies to what the selected deck holds, and whether it is heard: on and prepared too.
    bool previewApplies() const;
    bool previewHeard() const;

private:
    DeckEngine& decks;
    int chosen = 0;
};

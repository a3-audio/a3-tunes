// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <juce_core/juce_core.h>

#include <array>

// Which track file is on which deck, for the library's A and B badges: pure, no window. A deck
// without a track holds no file; the same file may be on both decks.
class DeckLoads
{
public:
    static constexpr int decks = 2;

    // `file` on `deck` (0 = A); an empty file: the deck holds nothing. A deck outside 0..1 is ignored.
    void set(int deck, const juce::File& file);
    // The empty file for a deck outside 0..1.
    const juce::File& fileOn(int deck) const;

    // Whether `file` is on `deck`; never for an empty file.
    bool isOn(int deck, const juce::File& file) const;
    // On any deck.
    bool isLoaded(const juce::File& file) const;
    // The badge's text: "A", "B", "AB" on both, empty on none.
    juce::String badge(const juce::File& file) const;

    bool operator==(const DeckLoads& other) const { return files == other.files; }
    bool operator!=(const DeckLoads& other) const { return !(*this == other); }

private:
    std::array<juce::File, decks> files;
};

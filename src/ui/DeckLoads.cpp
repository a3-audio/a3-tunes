// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "DeckLoads.h"

namespace
{
bool isDeck(int deck)
{
    return deck >= 0 && deck < DeckLoads::decks;
}
} // namespace

void DeckLoads::set(int deck, const juce::File& file)
{
    if (isDeck(deck))
        files[(size_t)deck] = file;
}

const juce::File& DeckLoads::fileOn(int deck) const
{
    static const juce::File none;
    return isDeck(deck) ? files[(size_t)deck] : none;
}

bool DeckLoads::isOn(int deck, const juce::File& file) const
{
    return isDeck(deck) && file != juce::File() && files[(size_t)deck] == file;
}

bool DeckLoads::isLoaded(const juce::File& file) const
{
    for (int deck = 0; deck < decks; ++deck)
        if (isOn(deck, file))
            return true;
    return false;
}

juce::String DeckLoads::badge(const juce::File& file) const
{
    juce::String text;
    for (int deck = 0; deck < decks; ++deck)
        if (isOn(deck, file))
            text << juce::String::charToString((juce::juce_wchar)('A' + deck));
    return text;
}

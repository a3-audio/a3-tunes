// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <juce_core/juce_core.h>

#include <array>
#include <optional>

// What the PLAY page gives the library, as rekordbox's PERFORMANCE mode switches it (mockup
// tunes-rekordbox-2026-12-08). decks: the decks alone, the page as it was before the browser.
// split: the decks' lanes shrink, the sphere and the desk stay, the library fills the page under
// them. browse: each deck keeps its header, its pads and its overview; the sphere and the desk step
// aside and the library takes the rest, with taller rows.
enum class PlayLayout
{
    decks,
    split,
    browse
};

namespace playlayout
{
constexpr std::array<PlayLayout, 3> all{PlayLayout::decks, PlayLayout::split, PlayLayout::browse};

// The key's text: DECKS, SPLIT, BROWSE.
inline juce::String name(PlayLayout layout)
{
    switch (layout)
    {
        case PlayLayout::split: return "SPLIT";
        case PlayLayout::browse: return "BROWSE";
        case PlayLayout::decks: break;
    }
    return "DECKS";
}

// The word settings.json keeps: decks, split, browse.
inline juce::String word(PlayLayout layout)
{
    return name(layout).toLowerCase();
}

// nullopt for anything that is not one of the words (a hand edit, a newer Tunes').
inline std::optional<PlayLayout> fromWord(const juce::String& text)
{
    for (const auto layout : all)
        if (text == word(layout))
            return layout;
    return std::nullopt;
}
} // namespace playlayout

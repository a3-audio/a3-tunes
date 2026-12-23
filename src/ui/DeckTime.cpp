// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "DeckTime.h"

#include <algorithm>

namespace decktime
{
Mode other(Mode mode)
{
    return mode == Mode::remain ? Mode::elapsed : Mode::remain;
}

juce::String word(Mode mode)
{
    return mode == Mode::remain ? "remain" : "elapsed";
}

std::optional<Mode> modeOf(const juce::String& text)
{
    for (const auto mode : {Mode::remain, Mode::elapsed})
        if (text == word(mode))
            return mode;
    return std::nullopt;
}

double remaining(const Deck& deck)
{
    const auto left = std::max(0.0, deck.length - deck.position);
    return deck.tempo > 0.0 ? left / deck.tempo : left;
}

Warning warningFor(const Deck& deck, const Limits& limits)
{
    if (deck.length <= 0.0 || deck.looping)
        return Warning::none;
    const auto left = remaining(deck);
    const auto within = [left](int seconds) { return seconds > 0 && left <= (double)seconds; };
    if (within(limits.blinkSeconds))
        return deck.playing ? Warning::blink : Warning::orange;
    return within(limits.warningSeconds) ? Warning::orange : Warning::none;
}
} // namespace decktime

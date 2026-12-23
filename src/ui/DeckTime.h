// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <juce_core/juce_core.h>

#include <optional>

// A deck's time to the end and the warning before it (decided 2026-12-23): the remaining time turns orange, then it
// blinks and the overview gets a blinking edge. Pure; whoever shows it gives the blink's phase.
namespace decktime
{
// Which of the two times a deck shows large; the other stands small beside it.
enum class Mode { remain, elapsed };
Mode other(Mode);
juce::String word(Mode); // what settings.json keeps
std::optional<Mode> modeOf(const juce::String& word);

enum class Warning { none, orange, blink };

// How many seconds before the end each stage begins; 0: that stage is off.
struct Limits
{
    int warningSeconds = 30;
    int blinkSeconds = 10;

    bool operator==(const Limits& o) const { return warningSeconds == o.warningSeconds && blinkSeconds == o.blinkSeconds; }
    bool operator!=(const Limits& o) const { return !(*this == o); }
};
constexpr int mostWarningSeconds = 600;

struct Deck
{
    double position = 0.0, length = 0.0; // seconds of the track
    double tempo = 1.0;                  // the pot's or SYNC's, without a bend: the number must not twitch
    bool playing = false;
    bool looping = false; // a running loop: the end comes no nearer
};

// Seconds on the clock on the wall until the track ends.
double remaining(const Deck&);
// In pause the colour stays and nothing blinks.
Warning warningFor(const Deck&, const Limits&);
} // namespace decktime

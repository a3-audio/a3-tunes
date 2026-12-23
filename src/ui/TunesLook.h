// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

// The look of the whole app, set as JUCE's default (TunesLookAsDefault): every TextButton is a raised key.
// An owner says what its key means, never how it looks: `buttonOnColourId` is the colour it lights up in, or a dark
// grey for "you are here"; a `buttonColourId` with a colour in it is a key that is always lit (LISTEN, DONE).
// Looks for one kind of control (the knobs', the keys' letter sizes) derive from it, so they keep its keys.
class TunesLook : public juce::LookAndFeel_V4
{
public:
    // Set on a key and true: the dark half of its blink. The owner keeps the beat and repaints the key.
    static const juce::Identifier blinkDark;

    TunesLook();

    void drawButtonBackground(juce::Graphics&, juce::Button&, const juce::Colour& ground, bool over, bool down) override;
    void drawButtonText(juce::Graphics&, juce::TextButton&, bool over, bool down) override;
};

// TunesLook as the default look while it lives. It outlives every component: a window goes before it.
class TunesLookAsDefault
{
public:
    TunesLookAsDefault() { juce::LookAndFeel::setDefaultLookAndFeel(&look); }
    ~TunesLookAsDefault() { juce::LookAndFeel::setDefaultLookAndFeel(nullptr); }

private:
    TunesLook look;

    JUCE_DECLARE_NON_COPYABLE(TunesLookAsDefault)
};

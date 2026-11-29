// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "StripModel.h"

#include <juce_gui_basics/juce_gui_basics.h>

#include <functional>

// Play/Pause, the position (m:ss.mmm of the length, and bar.beat) and the Stem/Original switch
// (two exclusive buttons). It shows what it is told; the window decides what a press does.
class TransportBar : public juce::Component
{
public:
    TransportBar();

    void setPlaying(bool);
    bool showsPlaying() const { return playing; }
    void setMode(StripMode);
    StripMode shownMode() const { return originalButton.getToggleState() ? StripMode::original : StripMode::stems; }
    void setPosition(double seconds, double lengthSeconds, const juce::String& barBeat);
    juce::String positionText() const { return position.getText(); }
    void setEnabledForTrack(bool hasTrack);

    // What a click does, callable from a test.
    void pressPlayPause();
    void pressMode(StripMode);

    std::function<void()> onPlayPause;
    std::function<void(StripMode)> onMode;

    void paint(juce::Graphics&) override;
    void resized() override;

private:
    juce::TextButton playButton{"Play"};
    juce::TextButton stemsButton{"Stems"};
    juce::TextButton originalButton{"Original"};
    juce::Label position;
    bool playing = false;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(TransportBar)
};

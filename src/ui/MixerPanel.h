// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "Mixer.h"

#include <juce_gui_basics/juce_gui_basics.h>

#include <array>
#include <memory>
#include <vector>

// The desk on screen (Mixer.h): a channel per deck -- GAIN, HI / MID / LO, the DJ filter (its
// frequency, ON and HP/LP), the four stem faders with a mute key each, VOLUME and a meter. MAIN, BOOTH
// and PHONES are not here: they are pots in the header row (OutputLevels). Laid out after StemDeck's
// mixer (knobs over faders, meters beside the fader), in Tunes' palette. Every control is 0..1 as on
// the wire and writes straight into the Mixer; a double click returns it to its start (EQ flat, the
// rest at unity). The meters show the peaks a timer takes from the Mixer, with a fall.
namespace desk
{
class KnobLook;
}

class MixerPanel : public juce::Component, private juce::Timer
{
public:
    enum class Control
    {
        gain,
        eqHigh,
        eqMid,
        eqLow,
        filter,
        volume
    };

    struct Levels
    {
        std::array<Mixer::Level, Mixer::channels> channels{};
    };

    explicit MixerPanel(Mixer&);
    ~MixerPanel() override;

    juce::Slider& slider(Control, int deck);
    juce::Slider& stemSlider(int deck, int stem);
    juce::Button& muteKey(int deck, int stem);
    juce::Button& filterKey(int deck);
    juce::Button& filterModeKey(int deck);
    // A knob's caption (GAIN, HI, MID, LOW, FILTER); null for VOLUME, which is a fader.
    const juce::Label* caption(Control, int deck) const;

    // The bars as shown now (peaks, linear), painted at once; the timer feeds them from the Mixer.
    void showLevels(const Levels&);

    juce::Rectangle<int> meterArea(int deck) const;

    void paint(juce::Graphics&) override;
    void resized() override;

private:
    struct Strip;
    void timerCallback() override;
    void paintMeter(juce::Graphics&, juce::Rectangle<int> area, Mixer::Level) const;

    Mixer& mixer;
    std::unique_ptr<desk::KnobLook> knobLook; // before the sliders that use it: it goes last
    std::vector<std::unique_ptr<Strip>> strips;
    Levels shown;

    JUCE_DECLARE_NON_COPYABLE(MixerPanel)
};

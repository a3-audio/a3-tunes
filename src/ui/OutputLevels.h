// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "Mixer.h"

#include <juce_gui_basics/juce_gui_basics.h>

#include <array>
#include <functional>
#include <memory>

namespace desk
{
class KnobLook;
}

// The desk's outputs in the window's header row (the tab row's right end): one pot each for MAIN, BOOTH
// and PHONES, its caption under it and its meter right beside it, and MIX right of PHONES (the phones
// between the cue and Main, Mixer::phonesMix; no meter of its own, available while PHONES is). The pots are 0..1 into the Mixer's
// main, booth and phones, which turn them into Core's stage law (top 0 dB, bottom silence); they start
// at unity, a double click returns them there. An output that does not play (the Booth while it is off
// or refused, the phones while the speakers play) keeps its place, greyed. The meters show the Mixer's
// output meters (a3::Meters: RMS as the lit segments, the peak as a line over them; the channels' zones), taken by a
// 30 Hz timer with a fall. Sizes are shares of the row's height.
class OutputLevels : public juce::Component, private juce::Timer
{
public:
    using Output = Mixer::Output;
    static constexpr int outputCount = 3;
    static constexpr int meterSegments = 10; // 6 dB each: the zones' limits stand between two
    using Levels = std::array<Mixer::OutputLevel, outputCount>; // by Output

    explicit OutputLevels(Mixer&);
    ~OutputLevels() override;

    // The width the three groups want in a row this high.
    static int widthFor(int rowHeight);

    juce::Slider& pot(Output);
    const juce::Label& caption(Output) const;
    juce::Rectangle<int> meterArea(Output) const;
    void setAvailable(Output, bool plays);
    juce::Slider& mixPot();
    const juce::Label& mixCaption() const;
    // A saved MIX at start: into the Mixer and the pot, not reported.
    void setMix(float);
    // MIX was chosen (a drag ended, a click or a double click): the window saves it.
    std::function<void(float)> onMixChosen;

    // The bars as shown now, painted at once; refreshLevels takes them from the Mixer (the timer's tick).
    void showLevels(const Levels&);
    void refreshLevels();
    const Levels& shown() const { return levels; }

    void paint(juce::Graphics&) override;
    void resized() override;

private:
    struct Group;
    void timerCallback() override;

    Mixer& mixer;
    std::unique_ptr<desk::KnobLook> knobLook; // before the pots that use it: it goes last
    std::array<std::unique_ptr<Group>, outputCount> groups;
    Levels levels{};
    std::unique_ptr<Group> mixGroup;

    JUCE_DECLARE_NON_COPYABLE(OutputLevels)
};

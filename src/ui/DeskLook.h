// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

#include <atomic>

// What the desk's controls share wherever they stand (MixerPanel on the PLAY page, OutputLevels in the
// header row): the knob's drawing, how a control binds to a desk value, and the meters' scale.
namespace desk
{
// StemDeck's knob (its DJLookAndFeel::drawRotarySlider) with every size a share of the knob's side: a rounded
// ring (the whole sweep as track, the value arc in the fill colour), inside it a raised body, lighter at the
// top, with a neutral pointer. JUCE's own knob insets ten pixels all round and its arc is up to eight pixels
// thick; in the dual view a knob has 25 to 40 pixels and that left a dot. A disabled knob is the same
// knob with a fainter arc, as in StemDeck; StemDeck draws no hover or drag state, so neither does this.
// A knob with this property set carries its text in its middle (the stem pots' G and W), a share of its side high.
inline const juce::Identifier centreText{"centreText"};

class KnobLook : public juce::LookAndFeel_V4
{
public:
    void drawRotarySlider(juce::Graphics&, int x, int y, int width, int height, float position, float startAngle,
                          float endAngle, juce::Slider&) override;

private:
    // Of the knob's side, except the last three: of the ring's radius, of the body's radius.
    static constexpr float insetShare = 0.04f, ringShare = 0.18f, bodyGapShare = 2.2f, disabledArcAlpha = 0.3f;
    static constexpr float pointerFromShare = 0.4f, pointerToShare = 0.9f, pointerFromWithTextShare = 0.7f, pointerWidthShare = 0.2f, centreTextShare = 0.3f;
};

// A slider bound to a desk value: it shows the value at start, writes every change, and a double click
// brings back the value it started with. In the palette, no text box, the name as its tooltip.
void bindToDesk(juce::Slider&, std::atomic<float>& value, const juce::String& name);

// A peak (or RMS) as a share of a meter's height: dB from meterFloorDb (0) to 0 dBFS (1).
constexpr float meterFloorDb = -60.0f;
float meterShare(float level);
} // namespace desk

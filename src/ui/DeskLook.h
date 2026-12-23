// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "KeyFace.h"
#include "TunesLook.h"

#include <atomic>

// What the desk's controls share wherever they stand (MixerPanel on the PLAY page, OutputLevels in the
// header row): the knob's drawing, how a control binds to a desk value, and the meters' scale.
namespace desk
{
// A knob with this property set carries its text in its middle (the stem pots' G and W), a share of its side high.
inline const juce::Identifier centreText{"centreText"};
// Set and true: the knob's rest is its middle (FILTER, the tempo), so its arc runs from there to the value.
inline const juce::Identifier bipolar{"bipolar"};

// The radii of a knob in a square of `side`, from the middle out. With ticks round it the ring is smaller.
struct KnobGeometry
{
    float body = 0.0f, seat = 0.0f;   // the raised cap and the dark ring it sits in
    float ring = 0.0f, stroke = 0.0f; // the middle of the value ring and its width
    float tickFrom = 0.0f, tickShort = 0.0f, tickLong = 0.0f; // 0 without ticks
};
KnobGeometry knobGeometry(float side, bool ticks);

struct KnobBody
{
    juce::Colour top, bottom;
};
KnobBody knobBodyOf(keyface::State);

// A knob as it stands, for paintKnob: `position` 0..1 between the two angles.
struct Knob
{
    float position = 0.0f, startAngle = 0.0f, endAngle = 0.0f;
    keyface::State state = keyface::State::idle;
    juce::Colour value, track, pointer;
    bool fromTheMiddle = false;
    juce::String text; // in the middle; a knob with a text is a small one and has no ticks
};
void paintKnob(juce::Graphics&, juce::Rectangle<float> bounds, const Knob&);
// Held, under the mouse, disabled or at rest: for a knob and for the fader's cap.
keyface::State stateOf(const juce::Slider&);

// Every rotary slider as a Knob, every size a share of its side (JUCE's own insets ten pixels all round, which left a
// dot at 25 to 40 pixels).
class KnobLook : public TunesLook
{
public:
    KnobLook();

    void drawRotarySlider(juce::Graphics&, int x, int y, int width, int height, float position, float startAngle,
                          float endAngle, juce::Slider&) override;
};

// A slider bound to a desk value: it shows the value at start, writes every change, and a double click
// brings back the value it started with. In the palette, no text box, the name as its tooltip.
void bindToDesk(juce::Slider&, std::atomic<float>& value, const juce::String& name);

// A peak (or RMS) as a share of a meter's height: dB from meterFloorDb (0) to 0 dBFS (1).
constexpr float meterFloorDb = -60.0f;
float meterShare(float level);
} // namespace desk

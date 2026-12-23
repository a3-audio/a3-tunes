// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "DeskLook.h"

#include "Palette.h"

#include <juce_audio_basics/juce_audio_basics.h>

#include <algorithm>
#include <cmath>

namespace desk
{
namespace
{
// Of the knob's side: what stays free round the ring; the ticks' ends, as radii.
constexpr float insetWithTicks = 0.13f, insetWithoutTicks = 0.04f;
constexpr float tickFromShare = 0.4f, tickShortShare = 0.455f, tickLongShare = 0.49f;
constexpr float seatShare = 0.02f, tickWidthShare = 0.018f, edgeWidthShare = 0.015f, centreTextShare = 0.3f;
// The ring's width of its outer radius; how far inside that radius the body begins, in ring widths.
constexpr float ringShare = 0.18f, bodyInset = 2.0f;
// The pointer, of the body's radius.
constexpr float pointerFrom = 0.4f, pointerFromWithText = 0.7f, pointerTo = 0.9f, pointerWidth = 0.2f;
constexpr int tickSteps = 10;
constexpr float edgeAngle = 1.1f; // the light on the body's upper edge: this far either side of the top
constexpr float edgeAlpha = 0.28f;
constexpr float restArc = 0.005f; // a bipolar knob closer to its middle than this is at rest

juce::Path arc(juce::Point<float> centre, float radius, float from, float to)
{
    juce::Path path;
    path.addCentredArc(centre.x, centre.y, radius, radius, 0.0f, from, to, true);
    return path;
}

juce::Rectangle<float> disc(juce::Point<float> centre, float radius)
{
    return juce::Rectangle<float>(radius * 2.0f, radius * 2.0f).withCentre(centre);
}

float alphaOf(const Knob& knob)
{
    return knob.state == keyface::State::disabled ? keyface::disabledAlpha : 1.0f;
}

void paintTicks(juce::Graphics& g, juce::Point<float> centre, float side, const Knob& knob)
{
    const auto size = knobGeometry(side, true);
    for (int t = 0; t <= tickSteps; ++t)
    {
        const auto isLong = t % (tickSteps / 2) == 0;
        const auto angle = knob.startAngle + (knob.endAngle - knob.startAngle) * (float)t / (float)tickSteps;
        g.setColour((isLong ? palette::original : palette::mark).withMultipliedAlpha(alphaOf(knob)));
        g.drawLine({centre.getPointOnCircumference(size.tickFrom, angle),
                    centre.getPointOnCircumference(isLong ? size.tickLong : size.tickShort, angle)},
                   std::max(1.0f, side * tickWidthShare));
    }
}

void paintRing(juce::Graphics& g, juce::Point<float> centre, const KnobGeometry& size, const Knob& knob)
{
    const juce::PathStrokeType stroke(size.stroke, juce::PathStrokeType::curved, juce::PathStrokeType::rounded);
    g.setColour(knob.track.withMultipliedAlpha(alphaOf(knob)));
    g.strokePath(arc(centre, size.ring, knob.startAngle, knob.endAngle), stroke);
    const auto rest = knob.fromTheMiddle ? 0.5f : 0.0f;
    if (knob.fromTheMiddle && std::abs(knob.position - rest) < restArc)
        return;
    const auto angleAt = [&knob](float position) { return knob.startAngle + position * (knob.endAngle - knob.startAngle); };
    g.setColour(knob.value.withMultipliedAlpha(alphaOf(knob)));
    g.strokePath(arc(centre, size.ring, angleAt(std::min(rest, knob.position)), angleAt(std::max(rest, knob.position))), stroke);
}

void paintBody(juce::Graphics& g, juce::Point<float> centre, float side, const KnobGeometry& size, const Knob& knob)
{
    const auto alpha = alphaOf(knob);
    g.setColour(palette::seat.withMultipliedAlpha(alpha));
    g.fillEllipse(disc(centre, size.seat));
    const auto body = knobBodyOf(knob.state);
    g.setGradientFill(juce::ColourGradient::vertical(body.top.withMultipliedAlpha(alpha), centre.y - size.body,
                                                     body.bottom.withMultipliedAlpha(alpha), centre.y + size.body));
    g.fillEllipse(disc(centre, size.body));
    const auto edge = std::max(1.0f, side * edgeWidthShare);
    g.setColour(palette::text.withAlpha(edgeAlpha * alpha));
    g.strokePath(arc(centre, size.body - edge * 0.5f, -edgeAngle, edgeAngle), juce::PathStrokeType(edge));
}

void paintPointer(juce::Graphics& g, juce::Point<float> centre, const KnobGeometry& size, const Knob& knob)
{
    // A letter in the middle leaves the pointer only the outer part of its length, so the two do not touch.
    const auto from = knob.text.isEmpty() ? pointerFrom : pointerFromWithText;
    const auto width = size.body * pointerWidth;
    juce::Path pointer;
    pointer.addRoundedRectangle(-width * 0.5f, -size.body * pointerTo, width, size.body * (pointerTo - from), width * 0.5f);
    g.setColour(knob.pointer.withMultipliedAlpha(alphaOf(knob)));
    const auto angle = knob.startAngle + knob.position * (knob.endAngle - knob.startAngle);
    g.fillPath(pointer, juce::AffineTransform::rotation(angle).translated(centre));
}
} // namespace

KnobGeometry knobGeometry(float side, bool ticks)
{
    const auto outer = side * (0.5f - (ticks ? insetWithTicks : insetWithoutTicks));
    KnobGeometry size;
    size.stroke = outer * ringShare;
    size.ring = outer - size.stroke * 0.5f;
    size.body = outer - size.stroke * bodyInset;
    size.seat = size.body + side * seatShare;
    if (!ticks)
        return size;
    size.tickFrom = side * tickFromShare;
    size.tickShort = side * tickShortShare;
    size.tickLong = side * tickLongShare;
    return size;
}

KnobBody knobBodyOf(keyface::State state)
{
    if (state == keyface::State::hover)
        return {palette::knobHoverTop, palette::knobHoverBottom};
    if (state == keyface::State::pressed)
        return {palette::knobHoverBottom, palette::knobHoverTop};
    return {palette::knobBodyTop, palette::knobBodyBottom};
}

void paintKnob(juce::Graphics& g, juce::Rectangle<float> bounds, const Knob& knob)
{
    const auto side = std::min(bounds.getWidth(), bounds.getHeight());
    const auto centre = bounds.getCentre();
    const auto ticks = knob.text.isEmpty();
    const auto size = knobGeometry(side, ticks);
    if (ticks)
        paintTicks(g, centre, side, knob);
    paintRing(g, centre, size, knob);
    paintBody(g, centre, side, size, knob);
    paintPointer(g, centre, size, knob);
    if (knob.text.isEmpty())
        return;
    g.setColour(palette::text.withMultipliedAlpha(alphaOf(knob)));
    g.setFont(juce::Font(juce::FontOptions(side * centreTextShare, juce::Font::bold)));
    g.drawText(knob.text, bounds, juce::Justification::centred, false);
}

keyface::State stateOf(const juce::Slider& slider)
{
    keyface::Condition condition;
    condition.enabled = slider.isEnabled();
    condition.down = slider.isMouseButtonDown();
    condition.over = slider.isMouseOver();
    return keyface::stateOf(condition);
}

KnobLook::KnobLook()
{
    setColour(juce::Slider::rotarySliderFillColourId, palette::lit);
    setColour(juce::Slider::rotarySliderOutlineColourId, palette::outline);
    setColour(juce::Slider::thumbColourId, palette::text);
}

void KnobLook::drawRotarySlider(juce::Graphics& g, int x, int y, int width, int height, float position, float startAngle,
                                float endAngle, juce::Slider& slider)
{
    Knob knob;
    knob.position = position;
    knob.startAngle = startAngle;
    knob.endAngle = endAngle;
    knob.state = stateOf(slider);
    knob.value = slider.findColour(juce::Slider::rotarySliderFillColourId);
    knob.track = slider.findColour(juce::Slider::rotarySliderOutlineColourId);
    knob.pointer = slider.findColour(juce::Slider::thumbColourId);
    knob.fromTheMiddle = slider.getProperties()[bipolar];
    knob.text = slider.getProperties()[centreText].toString();
    paintKnob(g, juce::Rectangle<int>(x, y, width, height).toFloat(), knob);
}

void bindToDesk(juce::Slider& slider, std::atomic<float>& value, const juce::String& name)
{
    slider.setName(name);
    slider.setRange(0.0, 1.0);
    slider.setValue(value.load(), juce::dontSendNotification);
    slider.setDoubleClickReturnValue(true, value.load());
    slider.setTextBoxStyle(juce::Slider::NoTextBox, true, 0, 0);
    slider.setColour(juce::Slider::rotarySliderFillColourId, palette::selected);
    slider.setColour(juce::Slider::rotarySliderOutlineColourId, palette::outline);
    slider.setColour(juce::Slider::trackColourId, palette::outline);
    slider.setColour(juce::Slider::thumbColourId, palette::text);
    slider.setColour(juce::Slider::backgroundColourId, palette::background);
    slider.setTooltip(name);
    slider.onValueChange = [&slider, &value] { value.store((float)slider.getValue()); };
}

float meterShare(float level)
{
    if (!(level > 0.0f))
        return 0.0f;
    const auto db = juce::Decibels::gainToDecibels(level, meterFloorDb);
    return juce::jlimit(0.0f, 1.0f, 1.0f - db / meterFloorDb);
}
} // namespace desk

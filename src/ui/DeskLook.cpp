// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "DeskLook.h"

#include "Palette.h"

#include <juce_audio_basics/juce_audio_basics.h>

#include <cmath>

namespace desk
{
void KnobLook::drawRotarySlider(juce::Graphics& g, int x, int y, int width, int height, float position, float startAngle,
                                float endAngle, juce::Slider& slider)
{
    const auto bounds = juce::Rectangle<int>(x, y, width, height).toFloat();
    const auto side = std::min(bounds.getWidth(), bounds.getHeight());
    const auto radius = side * (0.5f - insetShare);
    const auto stroke = radius * ringShare;
    const auto arcRadius = radius - stroke * 0.5f;
    const auto centre = bounds.getCentre();
    const auto angle = startAngle + position * (endAngle - startAngle);
    const juce::PathStrokeType ring(stroke, juce::PathStrokeType::curved, juce::PathStrokeType::rounded);

    juce::Path track;
    track.addCentredArc(centre.x, centre.y, arcRadius, arcRadius, 0.0f, startAngle, endAngle, true);
    g.setColour(slider.findColour(juce::Slider::rotarySliderOutlineColourId));
    g.strokePath(track, ring);
    juce::Path value;
    value.addCentredArc(centre.x, centre.y, arcRadius, arcRadius, 0.0f, startAngle, angle, true);
    const auto fill = slider.findColour(juce::Slider::rotarySliderFillColourId);
    g.setColour(slider.isEnabled() ? fill : fill.withAlpha(disabledArcAlpha));
    g.strokePath(value, ring);

    const auto bodyRadius = radius - stroke * bodyGapShare;
    g.setGradientFill(juce::ColourGradient(palette::knobBodyTop, centre.x, centre.y - bodyRadius, palette::knobBodyBottom,
                                           centre.x, centre.y + bodyRadius, false));
    g.fillEllipse(juce::Rectangle<float>(bodyRadius * 2.0f, bodyRadius * 2.0f).withCentre(centre));

    const auto text = slider.getProperties()[centreText].toString();
    // A letter in the middle leaves the pointer only the outer part of its length, so the two do not touch.
    const auto pointerFrom = text.isEmpty() ? pointerFromShare : pointerFromWithTextShare;
    const auto pointerWidth = bodyRadius * pointerWidthShare;
    juce::Path pointer;
    pointer.addRoundedRectangle(-pointerWidth * 0.5f, -bodyRadius * pointerToShare, pointerWidth,
                                bodyRadius * (pointerToShare - pointerFrom), pointerWidth * 0.5f);
    g.setColour(slider.findColour(juce::Slider::thumbColourId));
    g.fillPath(pointer, juce::AffineTransform::rotation(angle).translated(centre));
    if (text.isEmpty())
        return;
    g.setColour(slider.isEnabled() ? palette::text : palette::textDim);
    g.setFont(juce::Font(juce::FontOptions(side * centreTextShare, juce::Font::bold)));
    g.drawText(text, bounds, juce::Justification::centred, false);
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

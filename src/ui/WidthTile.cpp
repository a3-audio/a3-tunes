// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "WidthTile.h"

#include "Palette.h"

#include <a3t/Events.h>

#include <algorithm>

namespace
{
constexpr float potKeys = 2.2f;    // the pot's side, in keys at most
constexpr float valueKeys = 0.6f;  // the value's line, of a key's height

juce::String degreesText(double degrees)
{
    return juce::String(juce::roundToInt(degrees)) + juce::String::fromUTF8("\xc2\xb0");
}
} // namespace

juce::String WidthTile::valueTextFor(const Shown& shown)
{
    return (shown.own ? juce::String() : juce::String("LANE ")) + degreesText(shown.degrees);
}

juce::String WidthTile::widestValue()
{
    Shown widest;
    widest.degrees = a3t::maxWidthDegrees;
    return valueTextFor(widest);
}

WidthTile::WidthTile()
{
    widthPot.setLookAndFeel(&knobLook);
    widthPot.setSliderStyle(juce::Slider::RotaryHorizontalVerticalDrag);
    widthPot.setTextBoxStyle(juce::Slider::NoTextBox, true, 0, 0);
    widthPot.setRange(a3t::minWidthDegrees, a3t::maxWidthDegrees, 1.0);
    widthPot.setTooltip("WIDTH: how wide the stem sounds during the shot, 0 to 360 degrees; after the shot it has "
                        "its lane's width (W) again. Double-tap: the lane's width throughout");
    widthPot.setWantsKeyboardFocus(false);
    widthPot.onValueChange = [this] {
        if (onWidth)
            onWidth(widthPot.getValue());
    };
    widthPot.onDoubleTap = [this] {
        if (onLane)
            onLane();
    };
    widthPot.onDragStart = [this] {
        if (onGesture)
            onGesture(Gesture::begin);
    };
    widthPot.onDragEnd = [this] {
        if (onGesture)
            onGesture(Gesture::end);
    };
    addAndMakeVisible(widthPot);
    value.setJustificationType(juce::Justification::centred);
    value.setInterceptsMouseClicks(false, false);
    addAndMakeVisible(value);
    show({});
}

WidthTile::~WidthTile()
{
    widthPot.setLookAndFeel(nullptr);
}

void WidthTile::setKeys(const editpage::Keys& newKeys)
{
    keys = newKeys;
    resized();
    repaint();
}

void WidthTile::show(const Shown& shown)
{
    last = shown;
    widthPot.setValue(shown.degrees, juce::dontSendNotification);
    widthPot.setEnabled(shown.enabled);
    widthPot.setColour(juce::Slider::rotarySliderFillColourId, shown.own ? shown.accent : palette::outline);
    value.setText(valueTextFor(shown), juce::dontSendNotification);
    value.setColour(juce::Label::textColourId, shown.enabled && shown.own ? shown.accent : palette::textDim);
    repaint();
}

void WidthTile::paint(juce::Graphics& g)
{
    editpage::paintTile(g, getLocalBounds(), keys, badge, name);
    editpage::paintFoot(g, getLocalBounds(), keys, last.foot);
}

// The pot centred in the body, the value under it, the foot line under both. The value's letters are a key's,
// shrunk so the widest value fits the body's width.
void WidthTile::resized()
{
    if (keys.height <= 0)
        return;
    auto body = editpage::tileBody(getLocalBounds(), keys).withTrimmedBottom(keys.foot + keys.gap);
    const auto valueHeight = juce::roundToInt((float)keys.height * valueKeys);
    value.setBounds(body.removeFromBottom(valueHeight));
    body.removeFromBottom(keys.gap);
    const auto side = std::max(1, std::min({body.getWidth(), body.getHeight(),
                                            juce::roundToInt((float)keys.height * potKeys)}));
    widthPot.setBounds(body.withSizeKeepingCentre(side, side));
    const auto font = editpage::keyFont(keys, widestValue(), value.getWidth());
    value.setFont(juce::Font(font.withHeight(std::min(font.getHeight(), (float)valueHeight))));
}

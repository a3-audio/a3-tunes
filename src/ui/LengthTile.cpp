// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "LengthTile.h"

#include "Palette.h"
#include "ShotKeys.h"

#include <algorithm>
#include <cmath>

namespace
{
const std::vector<double> lengths{0.25, 0.5, 1.0, 2.0, 4.0, 8.0};
constexpr float potOfWidth = 0.45f;    // the pot's side, of the body's width at most
constexpr float valueOfHeight = 0.42f; // the value's letters, of the pot's side
constexpr float valueKeys = 0.6f;      // ... and of a key's height at most

// The detent nearest `bars`: a file's length between two presets shows at the closer one.
size_t detentOf(double bars)
{
    const auto at = std::min_element(lengths.begin(), lengths.end(),
                                     [bars](double a, double b) { return std::abs(a - bars) < std::abs(b - bars); });
    return (size_t)std::distance(lengths.begin(), at);
}
} // namespace

std::vector<double> LengthTile::presets()
{
    return lengths;
}

LengthTile::LengthTile()
{
    lengthPot.setLookAndFeel(&knobLook);
    lengthPot.setSliderStyle(juce::Slider::RotaryHorizontalVerticalDrag);
    lengthPot.setTextBoxStyle(juce::Slider::NoTextBox, true, 0, 0);
    lengthPot.setRange(0.0, (double)lengths.size() - 1.0, 1.0);
    lengthPot.setTooltip("LENGTH: how many bars the shot lasts, 1/4 to 8; double-tap: 4 bars");
    lengthPot.setWantsKeyboardFocus(false);
    lengthPot.onValueChange = [this] {
        const auto detent = (size_t)juce::jlimit(0, (int)lengths.size() - 1, juce::roundToInt(lengthPot.getValue()));
        if (onBars)
            onBars(lengths[detent]);
    };
    lengthPot.onDoubleTap = [this] {
        if (onBars)
            onBars(defaultBars);
    };
    addAndMakeVisible(lengthPot);
    value.setJustificationType(juce::Justification::centredLeft);
    value.setInterceptsMouseClicks(false, false);
    addAndMakeVisible(value);
    show({});
}

LengthTile::~LengthTile()
{
    lengthPot.setLookAndFeel(nullptr);
}

juce::String LengthTile::caption() const
{
    return last.isNew ? "LENGTH (NEW)" : "LENGTH";
}

void LengthTile::setKeys(const editpage::Keys& newKeys)
{
    keys = newKeys;
    resized();
    repaint();
}

void LengthTile::show(const Shown& shown)
{
    last = shown;
    lengthPot.setValue((double)detentOf(shown.bars), juce::dontSendNotification);
    lengthPot.setEnabled(shown.enabled);
    lengthPot.setColour(juce::Slider::rotarySliderFillColourId, shown.accent);
    value.setText(ShotKeys::lengthName(shown.bars), juce::dontSendNotification);
    value.setColour(juce::Label::textColourId, shown.enabled ? shown.accent : palette::textDim);
    repaint();
}

void LengthTile::paint(juce::Graphics& g)
{
    editpage::paintTile(g, getLocalBounds(), keys, "3", caption());
    editpage::paintFoot(g, getLocalBounds(), keys, last.foot);
}

// The pot at the body's left, the length beside it; the foot line under both.
void LengthTile::resized()
{
    if (keys.height <= 0)
        return;
    auto body = editpage::tileBody(getLocalBounds(), keys).withTrimmedBottom(keys.foot + keys.gap);
    const auto side = std::max(1, std::min(body.getHeight(), juce::roundToInt((float)body.getWidth() * potOfWidth)));
    lengthPot.setBounds(body.removeFromLeft(side).withSizeKeepingCentre(side, side));
    body.removeFromLeft(keys.gap);
    value.setBounds(body);
    const auto letters = std::min((float)side * valueOfHeight, (float)keys.height * valueKeys);
    value.setFont(juce::FontOptions(letters, juce::Font::bold));
}

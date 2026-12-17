// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "StartTile.h"

#include "Palette.h"

#include <algorithm>

namespace
{
constexpr float padShare = 0.52f;   // the small sphere, of the body's width
constexpr float nameShare = 0.32f;  // a pot's name, of a key's height
constexpr float valueShare = 0.42f; // a pot's value, of a key's height
constexpr float potKeys = 1.2f;     // a pot's side, in keys
constexpr float letterOfLine = 0.9f; // a label's letters, of its line

juce::String degreesText(double degrees)
{
    return juce::String(juce::roundToInt(degrees)) + juce::String::fromUTF8("\xc2\xb0");
}
} // namespace

StartTile::StartTile(const EditorStyle& style) : sphere(style)
{
    sphere.setTabsShown(false);
    sphere.setRecArmed(true); // a drag is always heard: it sets the start, it records nothing
    sphere.onBlob = [this](SphereView::Blob phase, SphereView::Direction direction) {
        if (!last.editable)
            return;
        if (phase == SphereView::Blob::down && onGesture)
            onGesture(Gesture::begin);
        if (onStart)
            onStart(direction.azimuth, direction.elevation);
        if (phase == SphereView::Blob::up && onGesture)
            onGesture(Gesture::end);
    };
    addAndMakeVisible(sphere);
    setUpPot(azimuthSlider, azimuthName, azimuthValue, "AZIMUTH", "AZIMUTH: where the stem starts around you; 0 is the front",
             -180.0, 180.0);
    setUpPot(elevationSlider, elevationName, elevationValue, "ELEVATION", "ELEVATION: how high the stem starts; 0 is ear height",
             -90.0, 90.0);
    azimuthSlider.onValueChange = [this] {
        if (onStart)
            onStart(azimuthSlider.getValue(), last.elevation);
    };
    elevationSlider.onValueChange = [this] {
        if (onStart)
            onStart(last.azimuth, elevationSlider.getValue());
    };
    // A double-tap: the front, ear height.
    azimuthSlider.onDoubleTap = [this] {
        if (onStart)
            onStart(0.0, last.elevation);
    };
    elevationSlider.onDoubleTap = [this] {
        if (onStart)
            onStart(last.azimuth, 0.0);
    };
    for (auto* pot : {&azimuthSlider, &elevationSlider})
    {
        pot->onDragStart = [this] {
            if (onGesture)
                onGesture(Gesture::begin);
        };
        pot->onDragEnd = [this] {
            if (onGesture)
                onGesture(Gesture::end);
        };
    }
    show({});
}

StartTile::~StartTile()
{
    azimuthSlider.setLookAndFeel(nullptr);
    elevationSlider.setLookAndFeel(nullptr);
}

void StartTile::setUpPot(juce::Slider& pot, juce::Label& name, juce::Label& value, const juce::String& word,
                         const juce::String& tip, double low, double high)
{
    pot.setLookAndFeel(&knobLook);
    pot.setSliderStyle(juce::Slider::RotaryHorizontalVerticalDrag);
    pot.setTextBoxStyle(juce::Slider::NoTextBox, true, 0, 0);
    pot.setRange(low, high, 1.0);
    pot.setTooltip(tip);
    pot.setWantsKeyboardFocus(false);
    addAndMakeVisible(pot);
    name.setText(word, juce::dontSendNotification);
    for (auto* label : {&name, &value})
    {
        label->setJustificationType(juce::Justification::centred);
        label->setInterceptsMouseClicks(false, false);
        addAndMakeVisible(label);
    }
    name.setColour(juce::Label::textColourId, palette::textDim);
    value.setColour(juce::Label::textColourId, palette::text);
}

void StartTile::setKeys(const editpage::Keys& newKeys)
{
    keys = newKeys;
    resized();
    repaint();
}

void StartTile::show(const Shown& shown)
{
    last = shown;
    sphere.setDirections(shown.directions);
    sphere.setSelectedStem(shown.stem);
    for (auto* pot : {&azimuthSlider, &elevationSlider})
    {
        pot->setColour(juce::Slider::rotarySliderFillColourId, shown.accent);
        pot->setEnabled(shown.editable);
    }
    azimuthSlider.setValue(shown.azimuth, juce::dontSendNotification);
    elevationSlider.setValue(shown.elevation, juce::dontSendNotification);
    azimuthValue.setText(degreesText(shown.azimuth), juce::dontSendNotification);
    elevationValue.setText(degreesText(shown.elevation), juce::dontSendNotification);
    for (auto* value : {&azimuthValue, &elevationValue})
        value->setColour(juce::Label::textColourId, shown.editable ? palette::text : palette::textDim);
    repaint();
}

void StartTile::paint(juce::Graphics& g)
{
    editpage::paintTile(g, getLocalBounds(), keys, "2", "START POSITION");
}

// The small sphere at the body's left, the two pots over each other at its right, both the body's full height.
void StartTile::resized()
{
    if (keys.height <= 0)
        return;
    auto body = editpage::tileBody(getLocalBounds(), keys);
    auto padArea = body.removeFromLeft(juce::roundToInt((float)body.getWidth() * padShare));
    body.removeFromLeft(keys.gap);
    const auto side = std::min(padArea.getWidth(), padArea.getHeight());
    sphere.setBounds(padArea.withSizeKeepingCentre(side, side));
    const auto nameHeight = juce::roundToInt((float)keys.height * nameShare);
    const auto valueHeight = juce::roundToInt((float)keys.height * valueShare);
    // The two pots share the column's height (no key under them since REC PATH went, 2026-12-17).
    const auto potSide = std::min({body.getWidth(), juce::roundToInt((float)keys.height * potKeys),
                                   (body.getHeight() - keys.gap) / 2 - nameHeight - valueHeight});
    const auto place = [&](juce::Slider& pot, juce::Label& name, juce::Label& value) {
        auto column = body.removeFromTop(potSide + nameHeight + valueHeight);
        pot.setBounds(column.removeFromTop(potSide).withSizeKeepingCentre(potSide, potSide));
        name.setBounds(column.removeFromTop(nameHeight));
        value.setBounds(column);
        name.setFont(juce::FontOptions((float)nameHeight * letterOfLine));
        value.setFont(juce::FontOptions((float)valueHeight * letterOfLine, juce::Font::bold));
    };
    place(azimuthSlider, azimuthName, azimuthValue);
    body.removeFromTop(keys.gap);
    place(elevationSlider, elevationName, elevationValue);
}

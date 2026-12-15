// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "ShotSettings.h"
#include "StepperCells.h"

#include "Palette.h"
#include "ShotKeys.h"

#include <algorithm>

namespace
{
const std::array<const char*, 4> shapeWords{"ORBIT", "CROSS", "RISE", "SCAT"}; // CROSS is the file's ping
const std::array<const char*, 4> sectionWords{"SHAPE", "LENGTH / SPEED", "DIRECTION", "HEIGHT"};
constexpr double maxHeightDegrees = 90.0;
const std::array<double, 5> rateSteps{0.25, 0.5, 1.0, 2.0, 4.0}; // the speed set: the rate pot is its index
constexpr float separatorShare = 1.4f; // a separator's slot, of the key gap
constexpr float seedFontShare = 0.3f;  // of a key's height
constexpr int keyRows = 2;             // each section's keys: two rows, centred in the box
} // namespace

ShotSettings::ShotSettings()
{
    const std::array<const char*, 4> shapeTips{"ORBIT: the stem circles; the speed sets the laps",
                                               "CROSS: the stem hops from side to side, a hop per beat at x1",
                                               "RISE: the stem climbs and narrows", "SCAT: the stem hops to places the seed picks"};
    for (size_t i = 0; i < shapeButtons.size(); ++i)
    {
        shapeButtons[i].setButtonText(shapeWords[i]);
        shapeButtons[i].setTooltip(shapeTips[i]);
        shapeButtons[i].onClick = [this, i] {
            if (onShape)
                onShape((a3t::Shape)i);
        };
    }
    slowerButton.setButtonText(juce::String::fromUTF8("\xe2\x97\x82"));
    fasterButton.setButtonText(juce::String::fromUTF8("\xe2\x96\xb8"));
    slowerButton.setTooltip("Slower");
    fasterButton.setTooltip("Faster");
    slowerButton.onClick = [this] {
        if (onSpeed)
            onSpeed(true);
    };
    fasterButton.onClick = [this] {
        if (onSpeed)
            onSpeed(false);
    };
    shorterButton.setButtonText(juce::String::fromUTF8("\xe2\x97\x82"));
    longerButton.setButtonText(juce::String::fromUTF8("\xe2\x96\xb8"));
    shorterButton.setTooltip("Shorter");
    longerButton.setTooltip("Longer");
    shorterButton.onClick = [this] {
        if (onShorter)
            onShorter();
    };
    longerButton.onClick = [this] {
        if (onLonger)
            onLonger();
    };
    forwardButton.setTooltip("The shot runs forward");
    reverseButton.setTooltip("The shot runs backwards: ORBIT turns the other way, CROSS hops in reverse");
    newSeedButton.setTooltip("A new random seed: another pattern of the same shape");
    forwardButton.onClick = [this] {
        if (onDirection)
            onDirection(false);
    };
    reverseButton.onClick = [this] {
        if (onDirection)
            onDirection(true);
    };
    newSeedButton.onClick = [this] {
        if (onNewSeed)
            onNewSeed();
    };
    for (auto* key : allKeys())
    {
        key->setWantsKeyboardFocus(false);
        key->setColour(juce::TextButton::buttonColourId, palette::key);
        key->setColour(juce::TextButton::buttonOnColourId, palette::selected);
        key->setColour(juce::TextButton::textColourOffId, palette::text);
        key->setColour(juce::TextButton::textColourOnId, palette::background);
        key->setLookAndFeel(&keyLook);
        addAndMakeVisible(key);
    }
    for (auto* label : {&speedLabel, &lengthLabel, &seedLabel})
    {
        label->setJustificationType(juce::Justification::centred);
        label->setColour(juce::Label::textColourId, palette::text);
        label->setInterceptsMouseClicks(false, false);
        addAndMakeVisible(label);
    }
    setUpPot(heightSlider, "HEIGHT: the elevation the wave starts from, 0 to 90 degrees", maxHeightDegrees, 1.0, Pot::height);
    setUpPot(depthSlider, "DEPTH: how far the wave lifts the stem above its height; 0 is off", maxHeightDegrees, 1.0, Pot::depth);
    setUpPot(rateSlider, "RATE: cycles of the wave across the shot (a speed step)", (double)rateSteps.size() - 1, 1.0, Pot::rate);
    heightSlider.onValueChange = [this] {
        touched = Pot::height;
        if (onHeight)
            onHeight(heightSlider.getValue());
        showReadout();
    };
    depthSlider.onValueChange = [this] {
        touched = Pot::depth;
        if (onDepth)
            onDepth(depthSlider.getValue());
        showReadout();
    };
    rateSlider.onValueChange = [this] {
        touched = Pot::rate;
        if (onRate)
            onRate(rateSteps[(size_t)juce::jlimit(0, (int)rateSteps.size() - 1, juce::roundToInt(rateSlider.getValue()))]);
        showReadout();
    };
    invertButton.setTooltip("Upside down: the wave runs down from the height (two stems inverted against each other move in counter-phase)");
    invertButton.onClick = [this] {
        if (onInvert)
            onInvert(!last.elevInvert);
    };
    heightLabel.setJustificationType(juce::Justification::centred);
    heightLabel.setColour(juce::Label::textColourId, palette::text);
    heightLabel.setColour(juce::Label::backgroundColourId, palette::key);
    heightLabel.setInterceptsMouseClicks(false, false);
    addAndMakeVisible(heightLabel);
    seedLabel.setColour(juce::Label::textColourId, palette::textDim);
    seedLabel.setJustificationType(juce::Justification::centredLeft);
    lengthLabel.setColour(juce::Label::backgroundColourId, palette::key);
    speedLabel.setColour(juce::Label::backgroundColourId, palette::key);
    show({});
}

ShotSettings::~ShotSettings()
{
    for (auto* key : allKeys())
        key->setLookAndFeel(nullptr);
    for (auto* pot : {&heightSlider, &depthSlider, &rateSlider})
        pot->setLookAndFeel(nullptr);
}

std::vector<juce::TextButton*> ShotSettings::allKeys()
{
    std::vector<juce::TextButton*> out;
    for (auto& key : shapeButtons)
        out.push_back(&key);
    out.insert(out.end(), {&slowerButton, &fasterButton, &shorterButton, &longerButton, &forwardButton, &reverseButton, &newSeedButton,
                           &invertButton});
    return out;
}

juce::StringArray ShotSettings::captions() const
{
    juce::StringArray out;
    for (const auto* word : sectionWords)
        out.add(juce::String(word) + (last.isNew ? " (NEW)" : ""));
    return out;
}

void ShotSettings::setKeys(const editpage::Keys& newKeys)
{
    keys = newKeys;
    resized();
    repaint();
}

void ShotSettings::setUpPot(juce::Slider& pot, const juce::String& tip, double maximum, double step, Pot)
{
    pot.setLookAndFeel(&knobLook);
    pot.setSliderStyle(juce::Slider::RotaryHorizontalVerticalDrag);
    pot.setTextBoxStyle(juce::Slider::NoTextBox, true, 0, 0);
    pot.setRange(0.0, maximum, step);
    pot.setTooltip(tip);
    pot.setWantsKeyboardFocus(false);
    addAndMakeVisible(pot);
}

void ShotSettings::showReadout()
{
    const auto autoOr = [](const std::optional<double>& value) {
        return value ? juce::String(juce::roundToInt(*value)) : juce::String("AUTO");
    };
    switch (touched)
    {
    case Pot::height: heightLabel.setText("HEIGHT " + autoOr(last.elevBase), juce::dontSendNotification); break;
    case Pot::depth: heightLabel.setText("DEPTH " + autoOr(last.elevDepth), juce::dontSendNotification); break;
    case Pot::rate: heightLabel.setText("RATE " + ShotKeys::bareSpeed(last.elevRate), juce::dontSendNotification); break;
    }
}

void ShotSettings::show(const Shown& shown)
{
    last = shown;
    for (size_t i = 0; i < shapeButtons.size(); ++i)
        shapeButtons[i].setToggleState(shown.enabled && (size_t)shown.shape == i, juce::dontSendNotification);
    speedLabel.setText(ShotKeys::bareSpeed(shown.speed), juce::dontSendNotification);
    lengthLabel.setText(ShotKeys::bareLength(shown.bars), juce::dontSendNotification);
    forwardButton.setToggleState(shown.enabled && !shown.reversed, juce::dontSendNotification);
    reverseButton.setToggleState(shown.enabled && shown.reversed, juce::dontSendNotification);
    seedLabel.setText("SEED " + (shown.seed ? juce::String(*shown.seed) : juce::String("random")), juce::dontSendNotification);
    const auto rateIndex = std::find(rateSteps.begin(), rateSteps.end(), shown.elevRate) - rateSteps.begin();
    heightSlider.setValue(shown.elevBase.value_or(0.0), juce::dontSendNotification);
    depthSlider.setValue(shown.elevDepth.value_or(0.0), juce::dontSendNotification);
    rateSlider.setValue((double)std::min<std::ptrdiff_t>(rateIndex, (std::ptrdiff_t)rateSteps.size() - 1), juce::dontSendNotification);
    invertButton.setToggleState(shown.enabled && shown.elevInvert, juce::dontSendNotification);
    for (auto* pot : {&heightSlider, &depthSlider, &rateSlider})
        pot->setEnabled(shown.enabled);
    showReadout();
    for (auto* key : allKeys())
        key->setEnabled(shown.enabled);
    // A new shot's seed is drawn when it is added: nothing to renew before.
    newSeedButton.setEnabled(shown.enabled && !shown.isNew);
    lengthLabel.setAlpha(shown.enabled ? 1.0f : 0.5f);
    speedLabel.setAlpha(shown.enabled ? 1.0f : 0.5f);
    repaint();
}

void ShotSettings::paint(juce::Graphics& g)
{
    editpage::paintBox(g, getLocalBounds(), keys, palette::outline);
    const auto words = captions();
    for (size_t i = 0; i < captionAreas.size(); ++i)
        editpage::paintCaption(g, captionAreas[i], words[(int)i], keys);
    for (const auto& slot : separators)
        editpage::paintSeparator(g, slot, keys);
}

// Three sections alike, each its caption's column and two rows of keys centred in the box.
void ShotSettings::resized()
{
    if (keys.height <= 0)
        return;
    const auto separatorWidth = juce::roundToInt((float)keys.gap * separatorShare) * 2;
    auto area = getLocalBounds().reduced(keys.padding);
    const auto sectionWidth = (area.getWidth() - 3 * separatorWidth) / 4;
    std::array<juce::Rectangle<int>, 4> sections;
    for (size_t i = 0; i < sections.size(); ++i)
    {
        sections[i] = area.removeFromLeft(sectionWidth);
        if (i < separators.size())
            separators[i] = area.removeFromLeft(separatorWidth);
    }
    const auto rowsHeight = keyRows * keys.height + (keyRows - 1) * keys.gap;
    std::array<std::array<juce::Rectangle<int>, 2>, 4> rows;
    for (size_t i = 0; i < sections.size(); ++i)
    {
        captionAreas[i] = sections[i].removeFromLeft(keys.caption);
        sections[i].removeFromLeft(keys.gap);
        auto keysArea = sections[i].withSizeKeepingCentre(sections[i].getWidth(), rowsHeight);
        rows[i][0] = keysArea.removeFromTop(keys.height);
        keysArea.removeFromTop(keys.gap);
        rows[i][1] = keysArea;
    }
    const auto halves = [this](juce::Rectangle<int> row) {
        auto left = row.removeFromLeft((row.getWidth() - keys.gap) / 2);
        row.removeFromLeft(keys.gap);
        return std::pair{left, row};
    };
    // SHAPE: CROSS SCAT over ORBIT RISE, as LIVE's tile has them.
    const auto [cross, scat] = halves(rows[0][0]);
    const auto [orbit, rise] = halves(rows[0][1]);
    shapeKey(a3t::Shape::ping).setBounds(cross);
    shapeKey(a3t::Shape::scat).setBounds(scat);
    shapeKey(a3t::Shape::orbit).setBounds(orbit);
    shapeKey(a3t::Shape::rise).setBounds(rise);
    // LENGTH / SPEED: the SPEED stepper over the LENGTH stepper, alike.
    const auto stepper = [this](juce::Rectangle<int> row, juce::TextButton& left, juce::TextButton& right,
                                juce::Label& readout) {
        const auto cells = steppercells::cellsFor(row, keys.gap);
        left.setBounds(cells.less);
        right.setBounds(cells.more);
        readout.setBounds(cells.readout);
    };
    stepper(rows[1][0], slowerButton, fasterButton, speedLabel);
    stepper(rows[1][1], shorterButton, longerButton, lengthLabel);
    // DIRECTION: FORWARD REVERSE over NEW SEED and the seed.
    const auto [forward, reverse] = halves(rows[2][0]);
    const auto [renew, seed] = halves(rows[2][1]);
    forwardButton.setBounds(forward);
    reverseButton.setBounds(reverse);
    newSeedButton.setBounds(renew);
    seedLabel.setBounds(seed);
    // HEIGHT: the three pots in a row over INVERT and the readout of the pot touched last.
    {
        auto potRow = rows[3][0];
        const auto potWidth = (potRow.getWidth() - 2 * keys.gap) / 3;
        for (auto* pot : {&heightSlider, &depthSlider, &rateSlider})
        {
            pot->setBounds(potRow.removeFromLeft(potWidth).withSizeKeepingCentre(std::min(potWidth, potRow.getHeight()), potRow.getHeight()));
            potRow.removeFromLeft(keys.gap);
        }
        const auto [invert, readout] = halves(rows[3][1]);
        invertButton.setBounds(invert);
        heightLabel.setBounds(readout);
    }
    keyLook.letterHeight = editpage::keyFont(keys, "NEW SEED", forward.getWidth()).getHeight();
    lengthLabel.setFont(juce::FontOptions(keyLook.letterHeight));
    speedLabel.setFont(juce::FontOptions(keyLook.letterHeight));
    seedLabel.setFont(juce::FontOptions((float)keys.height * seedFontShare));
    heightLabel.setFont(juce::FontOptions(keyLook.letterHeight));
    for (auto* key : allKeys())
        key->repaint();
}

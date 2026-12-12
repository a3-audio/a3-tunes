// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "ShotSettings.h"

#include "Palette.h"
#include "ShotKeys.h"

namespace
{
const std::array<const char*, 4> shapeWords{"ORBIT", "CROSS", "RISE", "SCAT"}; // CROSS is the file's ping
const std::array<const char*, 3> sectionWords{"SHAPE", "LENGTH / SPEED", "DIRECTION"};
constexpr float separatorShare = 1.4f; // a separator's slot, of the key gap
constexpr float seedFontShare = 0.3f;  // of a key's height
constexpr float readoutShare = 0.22f;  // a stepper's readout, of its width: small between two big keys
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
}

std::vector<juce::TextButton*> ShotSettings::allKeys()
{
    std::vector<juce::TextButton*> out;
    for (auto& key : shapeButtons)
        out.push_back(&key);
    out.insert(out.end(), {&slowerButton, &fasterButton, &shorterButton, &longerButton, &forwardButton, &reverseButton, &newSeedButton});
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

void ShotSettings::show(const Shown& shown)
{
    last = shown;
    for (size_t i = 0; i < shapeButtons.size(); ++i)
        shapeButtons[i].setToggleState(shown.enabled && (size_t)shown.shape == i, juce::dontSendNotification);
    speedLabel.setText(ShotKeys::speedName(shown.speed), juce::dontSendNotification);
    lengthLabel.setText(ShotKeys::lengthName(shown.bars), juce::dontSendNotification);
    forwardButton.setToggleState(shown.enabled && !shown.reversed, juce::dontSendNotification);
    reverseButton.setToggleState(shown.enabled && shown.reversed, juce::dontSendNotification);
    seedLabel.setText("SEED " + (shown.seed ? juce::String(*shown.seed) : juce::String("random")), juce::dontSendNotification);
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
    const auto sectionWidth = (area.getWidth() - 2 * separatorWidth) / 3;
    std::array<juce::Rectangle<int>, 3> sections;
    for (size_t i = 0; i < sections.size(); ++i)
    {
        sections[i] = area.removeFromLeft(sectionWidth);
        if (i < separators.size())
            separators[i] = area.removeFromLeft(separatorWidth);
    }
    const auto rowsHeight = keyRows * keys.height + (keyRows - 1) * keys.gap;
    std::array<std::array<juce::Rectangle<int>, 2>, 3> rows;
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
        const auto readoutWidth = juce::roundToInt((float)row.getWidth() * readoutShare);
        const auto keyWidth = (row.getWidth() - readoutWidth - 2 * keys.gap) / 2;
        left.setBounds(row.removeFromLeft(keyWidth));
        right.setBounds(row.removeFromRight(keyWidth));
        row.reduce(keys.gap, 0);
        readout.setBounds(row);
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
    keyLook.letterHeight = editpage::keyFont(keys, "NEW SEED", forward.getWidth()).getHeight();
    lengthLabel.setFont(juce::FontOptions(keyLook.letterHeight));
    speedLabel.setFont(juce::FontOptions(keyLook.letterHeight));
    seedLabel.setFont(juce::FontOptions((float)keys.height * seedFontShare));
    for (auto* key : allKeys())
        key->repaint();
}

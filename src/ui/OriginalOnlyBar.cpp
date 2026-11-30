// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "OriginalOnlyBar.h"

#include "Palette.h"

namespace
{
const juce::String separateHintText = "Needs the separator (Plan 13.6 / 15.3)";
// Shares of the bar's own width.
constexpr float buttonWidthShare = 0.12f;
constexpr float hintWidthShare = 0.24f;
constexpr float insetShare = 0.15f; // of the height
} // namespace

OriginalOnlyBar::OriginalOnlyBar()
{
    message.setText("Original only. Stem separation will be offered here.", juce::dontSendNotification);
    message.setColour(juce::Label::textColourId, palette::text);
    addAndMakeVisible(message);

    // Tunes has no tooltip window, and a disabled key shows none anyway: the reason is also written.
    hint.setText(separateHintText, juce::dontSendNotification);
    hint.setColour(juce::Label::textColourId, palette::textDim);
    hint.setJustificationType(juce::Justification::centredRight);
    addAndMakeVisible(hint);

    separateButton.setTooltip(separateHintText);
    separateButton.setEnabled(false);
    separateButton.onClick = [this] { pressSeparate(); };
    addAndMakeVisible(separateButton);
}

void OriginalOnlyBar::pressSeparate()
{
    if (!separateButton.isEnabled())
        return;
    if (onSeparate)
        onSeparate();
}

void OriginalOnlyBar::paint(juce::Graphics& g)
{
    g.fillAll(palette::panel);
    g.setColour(palette::outline);
    g.drawHorizontalLine(getHeight() - 1, 0.0f, (float)getWidth());
}

void OriginalOnlyBar::resized()
{
    auto area = getLocalBounds();
    const auto inset = juce::roundToInt((float)area.getHeight() * insetShare);
    area.reduce(inset, inset);
    separateButton.setBounds(area.removeFromRight(juce::roundToInt((float)getWidth() * buttonWidthShare)));
    area.removeFromRight(inset);
    hint.setBounds(area.removeFromRight(juce::roundToInt((float)getWidth() * hintWidthShare)));
    message.setBounds(area);
}

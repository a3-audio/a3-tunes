// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "ModeSwitch.h"

#include "Palette.h"

namespace
{
// The mockup's pill: 64 by 26 in a 92 wide tile; the knob 30 by 22 inside it; letters of its height.
constexpr float pillWidthShare = 0.7f, pillAspect = 26.0f / 64.0f, knobInset = 2.0f / 26.0f, letterShare = 0.55f;
} // namespace

ModeSwitch::ModeSwitch(juce::Colour channelColour) : juce::Button("S|O"), channel(channelColour)
{
    setWantsKeyboardFocus(false);
    setTooltip("S: the deck plays its stems; O: the original stereo track");
}

juce::Rectangle<float> ModeSwitch::pillArea() const
{
    const auto bounds = getLocalBounds().toFloat();
    auto width = bounds.getWidth() * pillWidthShare;
    auto height = width * pillAspect;
    if (height > bounds.getHeight())
    {
        height = bounds.getHeight();
        width = height / pillAspect;
    }
    return bounds.withSizeKeepingCentre(width, height);
}

void ModeSwitch::paintButton(juce::Graphics& g, bool highlighted, bool)
{
    const auto pill = pillArea();
    const auto radius = pill.getHeight() * 0.5f;
    g.setColour(juce::Colour(0xff08090a));
    g.fillRoundedRectangle(pill, radius);
    g.setColour(highlighted ? palette::textDim : palette::outline);
    g.drawRoundedRectangle(pill.reduced(0.5f), radius, 1.0f);

    const auto original = getToggleState();
    const auto inset = pill.getHeight() * knobInset;
    auto half = pill.reduced(inset);
    const auto knob = original ? half.removeFromRight(half.getWidth() * 0.5f) : half.removeFromLeft(half.getWidth() * 0.5f);
    g.setColour(isEnabled() ? channel : palette::textDim);
    g.fillRoundedRectangle(knob, knob.getHeight() * 0.5f);

    g.setFont(juce::FontOptions(pill.getHeight() * letterShare, juce::Font::bold));
    auto letters = pill;
    const auto left = letters.removeFromLeft(pill.getWidth() * 0.5f);
    g.setColour(original ? palette::textDim : palette::background);
    g.drawText("S", left, juce::Justification::centred, false);
    g.setColour(original ? palette::background : palette::textDim);
    g.drawText("O", letters, juce::Justification::centred, false);
}

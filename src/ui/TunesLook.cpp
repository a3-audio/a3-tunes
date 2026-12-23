// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "TunesLook.h"

#include "Palette.h"
#include "Surface.h"

#include <algorithm>

const juce::Identifier TunesLook::blinkDark{"blinkDark"};
const juce::Identifier TunesLook::inList{"inList"};

namespace
{
juce::Colour groundOf(const juce::Button& key)
{
    return key.findColour(key.getToggleState() ? juce::TextButton::buttonOnColourId : juce::TextButton::buttonColourId);
}

keyface::State stateOf(const juce::Button& key, juce::Colour ground, bool over, bool down)
{
    keyface::Condition condition;
    condition.enabled = key.isEnabled();
    condition.over = over;
    condition.down = down;
    condition.lit = !keyface::isPlainGround(ground);
    condition.here = key.getToggleState() && !condition.lit;
    condition.blinkDark = key.getProperties()[TunesLook::blinkDark];
    return keyface::stateOf(condition);
}

// A key at rest and a lit one wear their owner's ink; held, "here" and disabled look alike on every key.
juce::Colour inkOf(const juce::Button& key, keyface::State state, const keyface::Face& face)
{
    using keyface::State;
    if (state == State::idle || state == State::hover)
        return key.findColour(juce::TextButton::textColourOffId);
    if (state == State::lit)
        return key.findColour(key.getToggleState() ? juce::TextButton::textColourOnId : juce::TextButton::textColourOffId);
    return face.inkSeen();
}
} // namespace

TunesLook::TunesLook()
{
    setColour(juce::TextButton::buttonColourId, palette::key);
    setColour(juce::TextButton::buttonOnColourId, palette::lit);
    setColour(juce::TextButton::textColourOffId, palette::text);
    setColour(juce::TextButton::textColourOnId, palette::background);
    setControlColours();
}

void TunesLook::drawButtonBackground(juce::Graphics& g, juce::Button& button, const juce::Colour& ground, bool over, bool down)
{
    surface::paintKey(g, button.getLocalBounds().toFloat(), keyface::faceOf(stateOf(button, ground, over, down), ground));
}

// LookAndFeel_V2's text layout, unchanged (the owners measure their words with it); only the ink is the key's state's.
void TunesLook::drawButtonText(juce::Graphics& g, juce::TextButton& key, bool over, bool down)
{
    const auto ground = groundOf(key);
    const auto state = stateOf(key, ground, over, down);
    const auto font = getTextButtonFont(key, key.getHeight());
    g.setFont(font);
    g.setColour(inkOf(key, state, keyface::faceOf(state, ground)));

    const auto yIndent = std::min(4, key.proportionOfHeight(0.3f));
    const auto corner = std::min(key.getHeight(), key.getWidth()) / 2;
    const auto letters = juce::roundToInt(font.getHeight() * 0.6f);
    const auto left = std::min(letters, 2 + corner / (key.isConnectedOnLeft() ? 4 : 2));
    const auto right = std::min(letters, 2 + corner / (key.isConnectedOnRight() ? 4 : 2));
    const auto width = key.getWidth() - left - right;
    if (width > 0)
        g.drawFittedText(key.getButtonText(), left, yIndent, width, key.getHeight() - yIndent * 2, juce::Justification::centred, 2);
}

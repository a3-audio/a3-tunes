// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "HoldKey.h"

#include "Palette.h"
#include "Surface.h"

namespace
{
// Shares of the key's height.
constexpr float textShare = 0.34f;
constexpr int frameHz = 30;
constexpr float fillAlpha = 0.75f; // the held part, over the key
} // namespace

HoldKey::HoldKey(const juce::String& text) : juce::Button(text)
{
    setWantsKeyboardFocus(false);
}

HoldKey::~HoldKey()
{
    stopTimer();
}

void HoldKey::setHoldMs(int ms)
{
    hold = juce::jmax(0, ms);
}

float HoldKey::progress() const
{
    if (pressedAt < 0.0 || hold <= 0)
        return 0.0f;
    return (float)juce::jlimit(0.0, 1.0, (clock() - pressedAt) / (double)hold);
}

void HoldKey::tick()
{
    repaint();
    if (pressedAt < 0.0 || fired || progress() < 1.0f)
        return;
    fired = true;
    stopTimer();
    if (onFire)
        onFire();
}

void HoldKey::buttonStateChanged()
{
    if (hold <= 0)
        return;
    if (getState() == buttonDown && pressedAt < 0.0)
    {
        pressedAt = clock();
        fired = false;
        startTimerHz(frameHz);
    }
    else if (getState() != buttonDown)
    {
        pressedAt = -1.0;
        stopTimer();
    }
    repaint();
}

void HoldKey::clicked()
{
    if (hold <= 0 && onFire)
        onFire();
}

// While it is held for its time the key stays as it is and fills with red; only a key that acts at once presses in.
void HoldKey::paintButton(juce::Graphics& g, bool highlighted, bool down)
{
    const auto filling = down && hold > 0;
    keyface::Condition condition;
    condition.enabled = isEnabled();
    condition.over = highlighted && !filling;
    condition.down = down && !filling;
    const auto state = keyface::stateOf(condition);
    const auto face = keyface::faceOf(state, {});
    const auto bounds = getLocalBounds().toFloat();
    surface::paintKey(g, bounds, face);
    if (const auto done = progress(); done > 0.0f)
        paintHeldPart(g, bounds, done);

    const auto atRest = state == keyface::State::idle || state == keyface::State::hover;
    g.setColour(filling ? palette::inkBright : atRest ? palette::deleteInk : face.inkSeen());
    g.setFont(juce::FontOptions((float)getHeight() * textShare, juce::Font::bold));
    g.drawFittedText(getButtonText(), getLocalBounds(), juce::Justification::centred, 1, 0.8f);
}

void HoldKey::paintHeldPart(juce::Graphics& g, juce::Rectangle<float> bounds, float share)
{
    auto red = keyface::faceOf(keyface::State::lit, palette::rec);
    red.seat = juce::Colours::transparentBlack;
    red.alpha = fillAlpha;
    const juce::Graphics::ScopedSaveState saved(g);
    g.reduceClipRegion(bounds.withWidth(bounds.getWidth() * share).toNearestInt());
    surface::paintKey(g, bounds, red);
}

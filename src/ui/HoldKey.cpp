// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "HoldKey.h"

#include "Palette.h"

namespace
{
// Shares of the key's height.
constexpr float cornerShare = 0.1f;
constexpr float textShare = 0.34f;
constexpr int frameHz = 30;
constexpr float groundAlpha = 0.18f; // the danger colour's ground at rest
constexpr float fillAlpha = 0.45f;   // the held part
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

void HoldKey::paintButton(juce::Graphics& g, bool highlighted, bool down)
{
    const auto box = getLocalBounds().toFloat().reduced(0.5f);
    const auto corner = (float)getHeight() * cornerShare;
    g.setColour(palette::key.brighter(highlighted || down ? 0.1f : 0.0f));
    g.fillRoundedRectangle(box, corner);
    g.setColour(palette::rec.withAlpha(isEnabled() ? groundAlpha : groundAlpha / 2));
    g.fillRoundedRectangle(box, corner);
    if (const auto done = progress(); done > 0.0f)
    {
        g.saveState();
        g.reduceClipRegion(box.withWidth(box.getWidth() * done).toNearestInt());
        g.setColour(palette::rec.withAlpha(fillAlpha));
        g.fillRoundedRectangle(box, corner);
        g.restoreState();
    }
    g.setColour(palette::rec);
    g.drawRoundedRectangle(box, corner, 1.0f);
    g.setColour(isEnabled() ? palette::rec : palette::rec.withAlpha(0.5f));
    g.setFont(juce::FontOptions((float)getHeight() * textShare, juce::Font::bold));
    g.drawFittedText(getButtonText(), getLocalBounds(), juce::Justification::centred, 1, 0.8f);
}

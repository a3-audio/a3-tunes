// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "ViewKeys.h"

#include "Palette.h"

namespace
{
const std::array<const char*, 3> viewWords{"Top", "Side", "3D tilt"};
const std::array<const char*, 3> viewTips{"The sphere from above: front up, left left",
                                          "The sphere from the right: front to the right, up up",
                                          "The sphere from behind and above"};
} // namespace

ViewKeys::ViewKeys(SphereView& view) : sphere(view)
{
    for (size_t i = 0; i < buttons.size(); ++i)
    {
        auto& key = buttons[i];
        key.setButtonText(viewWords[i]);
        key.setTooltip(viewTips[i]);
        key.setWantsKeyboardFocus(false);
        key.setColour(juce::TextButton::buttonColourId, palette::key);
        key.setColour(juce::TextButton::buttonOnColourId, palette::selected);
        key.setColour(juce::TextButton::textColourOffId, palette::text);
        key.setColour(juce::TextButton::textColourOnId, palette::background);
        key.setLookAndFeel(&keyLook);
        key.onClick = [this, i] {
            sphere.setView((SphereView::View)i);
            refresh();
        };
        addAndMakeVisible(key);
    }
    refresh();
}

ViewKeys::~ViewKeys()
{
    for (auto& key : buttons)
        key.setLookAndFeel(nullptr);
}

void ViewKeys::setKeys(const editpage::Keys& newKeys)
{
    keys = newKeys;
    resized();
    repaint();
}

void ViewKeys::refresh()
{
    for (size_t i = 0; i < buttons.size(); ++i)
        buttons[i].setToggleState((size_t)sphere.view() == i, juce::dontSendNotification);
}

void ViewKeys::paint(juce::Graphics& g)
{
    editpage::paintBox(g, getLocalBounds(), keys, palette::outline);
}

void ViewKeys::resized()
{
    if (keys.height <= 0)
        return;
    auto row = getLocalBounds().reduced(keys.padding, 0).withSizeKeepingCentre(getWidth() - 2 * keys.padding, keys.height);
    for (auto& key : buttons)
    {
        key.setBounds(row.removeFromLeft(keys.width));
        row.removeFromLeft(keys.gap);
    }
    keyLook.letterHeight = editpage::keyFont(keys, "3D tilt", keys.width).getHeight();
}

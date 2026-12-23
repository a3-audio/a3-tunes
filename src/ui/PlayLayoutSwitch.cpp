// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "PlayLayoutSwitch.h"

#include "Palette.h"
#include "TunesLook.h"

namespace
{
// Shares of the row's height, as the tab row's own keys (TabBar) take theirs.
constexpr float paddingShare = 0.12f; // around the keys
constexpr float keyWidthShare = 1.3f;
constexpr float letterShare = 0.32f;  // of a key's height

const char* const tips[] = {
    "The decks alone: lanes, sphere and desk as before",
    "The library under the decks: shorter lanes, sphere and desk stay",
    "The library over most of the page: each deck keeps its header, pads and overview",
};

void styleKey(juce::TextButton& key)
{
    key.setColour(juce::TextButton::buttonColourId, palette::panel);
    key.setColour(juce::TextButton::buttonOnColourId, palette::selected);
    key.setColour(juce::TextButton::textColourOffId, palette::textDim);
    key.setColour(juce::TextButton::textColourOnId, palette::background);
    key.setColour(juce::ComboBox::outlineColourId, palette::outline);
}
} // namespace

// The keys' letters: a share of the key, not JUCE's 16 px at most.
class PlayLayoutSwitch::KeyLook : public TunesLook
{
public:
    juce::Font getTextButtonFont(juce::TextButton&, int buttonHeight) override
    {
        return juce::FontOptions((float)buttonHeight * letterShare);
    }
};

PlayLayoutSwitch::PlayLayoutSwitch() : look(std::make_unique<KeyLook>())
{
    for (size_t i = 0; i < keys.size(); ++i)
    {
        const auto layout = playlayout::all[i];
        auto& key = keys[i];
        key.setButtonText(playlayout::name(layout));
        key.setTooltip(tips[i]);
        // One group of keys: the middle one squares its sides off, as a segmented switch.
        key.setConnectedEdges((i > 0 ? juce::Button::ConnectedOnLeft : 0)
                              | (i + 1 < keys.size() ? juce::Button::ConnectedOnRight : 0));
        key.onClick = [this, layout] { select(layout); };
        styleKey(key);
        key.setLookAndFeel(look.get());
        addAndMakeVisible(key);
    }
    light();
}

PlayLayoutSwitch::~PlayLayoutSwitch()
{
    for (auto& key : keys)
        key.setLookAndFeel(nullptr);
}

void PlayLayoutSwitch::select(PlayLayout layout)
{
    if (layout == shown)
        return light(); // a press on the lit key leaves it lit
    shown = layout;
    light();
    if (onChange)
        onChange(layout);
}

void PlayLayoutSwitch::show(PlayLayout layout)
{
    shown = layout;
    light();
}

const juce::TextButton& PlayLayoutSwitch::key(PlayLayout layout) const
{
    return keys[(size_t)layout];
}

void PlayLayoutSwitch::light()
{
    for (size_t i = 0; i < keys.size(); ++i)
        keys[i].setToggleState(playlayout::all[i] == shown, juce::dontSendNotification);
}

int PlayLayoutSwitch::widthFor(int rowHeight)
{
    const auto height = (float)rowHeight;
    return juce::roundToInt(height * (keyWidthShare * (float)playlayout::all.size() + 2.0f * paddingShare));
}

void PlayLayoutSwitch::resized()
{
    const auto padding = juce::roundToInt((float)getHeight() * paddingShare);
    auto area = getLocalBounds().reduced(padding);
    const auto width = area.getWidth() / (int)keys.size();
    for (auto& key : keys)
        key.setBounds(area.removeFromLeft(width));
}

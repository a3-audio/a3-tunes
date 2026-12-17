// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "TabBar.h"

#include "Palette.h"

#include <algorithm>

namespace
{
// Shares of the bar's height (the mockup play-mirrored: a 46 unit row of keys about 1.6 of it wide).
constexpr float keyWidthShare = 1.6f;  // a page key
constexpr float subWidthShare = 1.5f;  // a sub-tab key (STEM fits)
constexpr float dividerShare = 0.3f;   // the room between LIVE and the editor's keys
constexpr float gapShare = 0.17f;      // between the keys

const char* const tabTips[tabs::tabCount] = {
    "LIVE: the decks over the library: play, mix and load",
    "The editor (its keys are STEM, 3D, GRID and CUE)",
};
const char* const subTips[tabs::subCount] = {
    "The 3D event editor",
    "The beat grid editor",
    "The hot cue and loop editor",
    "The file's stems, its track fields and the original's tags",
    "The track's tags: tap one to set or clear it",
};

void styleKey(juce::TextButton& key)
{
    key.setColour(juce::TextButton::buttonColourId, palette::panel);
    key.setColour(juce::TextButton::buttonOnColourId, palette::outline);
    key.setColour(juce::TextButton::textColourOffId, palette::textDim);
    key.setColour(juce::TextButton::textColourOnId, palette::text);
    key.setColour(juce::ComboBox::outlineColourId, palette::outline);
}
} // namespace

int TabBar::widthFor(int barHeight)
{
    const auto height = (float)barHeight;
    const auto gap = juce::roundToInt(height * gapShare);
    return juce::roundToInt(height * (keyWidthShare + dividerShare + subWidthShare * (float)tabs::subCount))
           + gap * (1 + tabs::subCount);
}

TabBar::TabBar()
{
    for (int i = 0; i < tabs::tabCount; ++i)
    {
        const auto tab = tabs::tabAt(i);
        auto& key = keys[(size_t)i];
        key.setButtonText(tabs::TabModel::name(tab));
        key.setTooltip(tabTips[i]);
        key.onClick = [this, tab] { select(tab); };
        styleKey(key);
        addAndMakeVisible(key);
    }
    for (int i = 0; i < tabs::subCount; ++i)
    {
        const auto sub = tabs::subAt(i);
        auto& key = subKeys[(size_t)i];
        key.setButtonText(tabs::TabModel::name(sub));
        key.setTooltip(subTips[i]);
        key.setEnabled(tabs::TabModel::enabled(sub));
        key.onClick = [this, sub] { select(sub); };
        styleKey(key);
        addAndMakeVisible(key);
    }
    keys[(size_t)tabs::Tab::edit].setVisible(false); // the sub-keys are the way in
    showState();
}

void TabBar::select(tabs::Tab tab)
{
    apply(tabModel.select(tab));
}

void TabBar::select(tabs::Sub sub)
{
    apply(tabModel.select(sub));
}

void TabBar::apply(tabs::Effect effect)
{
    if (effect == tabs::Effect::nothing)
        return;
    showState();
    if (onEffect)
        onEffect(effect);
}

const juce::TextButton& TabBar::key(tabs::Tab tab) const
{
    return keys[(size_t)tab];
}

const juce::TextButton& TabBar::key(tabs::Sub sub) const
{
    return subKeys[(size_t)sub];
}

void TabBar::showState()
{
    for (int i = 0; i < tabs::tabCount; ++i)
        keys[(size_t)i].setToggleState(tabModel.lit(tabs::tabAt(i)), juce::dontSendNotification);
    for (int i = 0; i < tabs::subCount; ++i)
    {
        subKeys[(size_t)i].setToggleState(tabModel.lit(tabs::subAt(i)), juce::dontSendNotification);
    }
    resized();
    repaint();
}

void TabBar::paint(juce::Graphics& g)
{
    g.fillAll(palette::background);
}

// The keys fill the bar's height, from its left; narrower together when the bar is narrower than they need
// (only the keys narrow: the gaps stay).
void TabBar::resized()
{
    auto area = getLocalBounds();
    const auto height = (float)getHeight();
    const auto gap = juce::roundToInt(height * gapShare);
    const auto wanted = height * (keyWidthShare + dividerShare + subWidthShare * (float)tabs::subCount);
    const auto gaps = (float)(gap * (1 + tabs::subCount));
    const auto fit = std::min(1.0f, std::max(0.0f, (float)area.getWidth() - gaps) / wanted);
    const auto width = [&](float share) { return juce::roundToInt(height * share * fit); };

    auto& live = keys[(size_t)tabs::Tab::play];
    live.setBounds(area.removeFromLeft(width(keyWidthShare)));
    area.removeFromLeft(gap + width(dividerShare));
    for (auto& key : subKeys)
    {
        key.setBounds(area.removeFromLeft(width(subWidthShare)));
        area.removeFromLeft(gap);
    }
}

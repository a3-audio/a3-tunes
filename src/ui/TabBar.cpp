// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "TabBar.h"

#include "Palette.h"

#include <algorithm>

namespace
{
// Shares of the bar's height (the mockup's 1440 x 900: a 52 px row of 104 px keys).
constexpr float paddingShare = 0.12f;  // around the keys
constexpr float keyWidthShare = 2.1f;  // a page key
constexpr float subWidthShare = 1.45f; // a sub-tab key
constexpr float groupGapShare = 0.5f;  // between MENU and PLAY
constexpr float arrowShare = 0.4f;     // the "›" between EDIT and its sub-tabs
constexpr float underlineShare = 0.06f; // the "in view" line under a key
constexpr float hintTextShare = 0.3f;
constexpr float arrowTextShare = 0.5f; // of a key's height
constexpr int firstPlayKey = (int)tabs::Tab::play;

const juce::String arrow = juce::String::fromUTF8("\xe2\x80\xba");

const char* const tabTips[tabs::tabCount] = {
    "The library: its folders and playlists, beside the tracks",
    "The library: every track, sortable; a double-click opens it",
    "Not built yet: tags and tag filters",
    "Not built yet: playlists as a page (today in the library's tree)",
    "Not built yet: a search page (today the library's search field)",
    "Settings: library folders, separation, preview, output (Ctrl+,)",
    "The shown track: transport, waveforms, sphere and the 3D editor",
    "Edit the shown track; 3D is the event editor",
};
const char* const subTips[tabs::subCount] = {
    "Not built yet: the file's stems and their metadata",
    "The 3D event editor",
    "Not built yet: the beat grid editor",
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

TabBar::TabBar()
{
    for (int i = 0; i < tabs::tabCount; ++i)
    {
        const auto tab = tabs::tabAt(i);
        auto& key = keys[(size_t)i];
        key.setButtonText(tabs::TabModel::name(tab));
        key.setTooltip(tabTips[i]);
        key.setEnabled(tabs::TabModel::enabled(tab));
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
        addChildComponent(key);
    }
    hintLabel.setColour(juce::Label::textColourId, palette::textDim);
    hintLabel.setJustificationType(juce::Justification::centredRight);
    addAndMakeVisible(hintLabel);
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
        subKeys[(size_t)i].setVisible(tabModel.subTabsShown());
    }
    hintLabel.setText(tabModel.page() == tabs::Page::library ? "SOURCE and BROWSE: columns of one page"
                                                         : "PLAY + EDIT " + arrow + " 3D in one window",
                 juce::dontSendNotification);
    resized();
    repaint();
}

void TabBar::paint(juce::Graphics& g)
{
    g.fillAll(palette::background);
    if (!tabModel.subTabsShown())
        return;
    const auto edit = key(tabs::Tab::edit).getBounds();
    const auto firstSub = key(tabs::Sub::stem).getBounds();
    g.setColour(palette::textDim);
    g.setFont(juce::FontOptions((float)edit.getHeight() * arrowTextShare));
    g.drawText(arrow, edit.withLeft(edit.getRight()).withRight(firstSub.getX()), juce::Justification::centred);
}

// A key of the shown page that is not the lit one: a line under it.
void TabBar::paintOverChildren(juce::Graphics& g)
{
    g.setColour(palette::text);
    const auto line = std::max(2, juce::roundToInt((float)getHeight() * underlineShare));
    for (int i = 0; i < tabs::tabCount; ++i)
    {
        if (!tabModel.inView(tabs::tabAt(i)))
            continue;
        const auto bounds = keys[(size_t)i].getBounds();
        g.fillRect(bounds.withTop(bounds.getBottom() - line).reduced(line * 2, 0));
    }
}

void TabBar::resized()
{
    auto area = getLocalBounds();
    const auto height = (float)getHeight();
    area.reduce(juce::roundToInt(height * paddingShare), juce::roundToInt(height * paddingShare));
    const auto gap = juce::roundToInt(height * paddingShare);
    // The preferred widths, made narrower together when the window is narrower than they need.
    const auto subs = tabModel.subTabsShown() ? tabs::subCount : 0;
    // Only the keys narrow: the gaps between them stay, so they come off the width first (scaled
    // with the keys, the last key ran past the bar's end and read "G...").
    const auto wanted = height * (keyWidthShare * tabs::tabCount + groupGapShare + arrowShare + subWidthShare * (float)subs);
    const auto gaps = (float)(gap * (tabs::tabCount + subs));
    const auto fit = std::min(1.0f, std::max(0.0f, (float)area.getWidth() - gaps) / wanted);
    const auto width = [&](float share) { return juce::roundToInt(height * share * fit); };

    for (int i = 0; i < tabs::tabCount; ++i)
    {
        if (i == firstPlayKey)
            area.removeFromLeft(width(groupGapShare));
        keys[(size_t)i].setBounds(area.removeFromLeft(width(keyWidthShare)));
        area.removeFromLeft(gap);
    }
    if (subs > 0)
    {
        area.removeFromLeft(width(arrowShare));
        for (auto& key : subKeys)
        {
            key.setBounds(area.removeFromLeft(width(subWidthShare)));
            area.removeFromLeft(gap);
        }
    }
    hintLabel.setFont(juce::FontOptions(height * hintTextShare));
    hintLabel.setBounds(area);
    // Whole or not at all: cut short it read "PLAY + EDIT > 3..." over two lines.
    const auto needed = juce::GlyphArrangement::getStringWidthInt(hintLabel.getFont(), hintLabel.getText())
                        + hintLabel.getBorderSize().getLeftAndRight();
    hintLabel.setVisible(area.getWidth() >= needed);
}

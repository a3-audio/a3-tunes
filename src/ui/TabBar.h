// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "TabModel.h"

#include <juce_gui_basics/juce_gui_basics.h>

#include <array>
#include <functional>

// The row of page keys over the window (TabModel): SOURCE · BROWSE · TAGS · PLAYLIST · SEARCH · MENU,
// then PLAY · EDIT and, with that page, EDIT's STEM · 3D · GRID. Drawn in the palette as the
// mockup of 2026-12-06 draws it: the lit key raised, a key of the same page underlined ("in view"),
// a key without a page dimmed and inert, never hidden. A key asks the model; the window hears what
// to do (onEffect) and shows the page. A short line at the right end says what the page holds.
class TabBar : public juce::Component
{
public:
    TabBar();

    // What a press does, callable from the window and a test: the model's answer goes to onEffect,
    // unless it is nothing.
    void select(tabs::Tab);
    void select(tabs::Sub);
    std::function<void(tabs::Effect)> onEffect;

    const tabs::TabModel& model() const { return tabModel; }
    const juce::TextButton& key(tabs::Tab) const;
    const juce::TextButton& key(tabs::Sub) const;

    void paint(juce::Graphics&) override;
    void paintOverChildren(juce::Graphics&) override;
    void resized() override;

private:
    void apply(tabs::Effect);
    void showState();

    tabs::TabModel tabModel;
    std::array<juce::TextButton, tabs::tabCount> keys;
    std::array<juce::TextButton, tabs::subCount> subKeys;
    juce::Label hint;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(TabBar)
};

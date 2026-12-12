// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "TabModel.h"

#include <juce_gui_basics/juce_gui_basics.h>

#include <array>
#include <functional>

// The page keys at the left of the window's key row (TabModel): LIVE, then the editor's
// STEM · 3D · GRID · CUE (no EDIT key). Drawn in the palette as the mockup draws them: the lit key
// raised, a sub-tab without a page dimmed and inert, always shown. A key asks the model;
// the window hears what to do (onEffect) and shows the page. The pots and the gear key beside it are the
// window's.
class TabBar : public juce::Component
{
public:
    TabBar();

    // The width the keys want in a bar of this height (the bar fits them in less).
    static int widthFor(int barHeight);

    // What a press does, callable from the window and a test: the model's answer goes to onEffect,
    // unless it is nothing.
    void select(tabs::Tab);
    void select(tabs::Sub);
    std::function<void(tabs::Effect)> onEffect;

    const tabs::TabModel& model() const { return tabModel; }
    const juce::TextButton& key(tabs::Tab) const;
    const juce::TextButton& key(tabs::Sub) const;

    void paint(juce::Graphics&) override;
    void resized() override;

private:
    void apply(tabs::Effect);
    void showState();

    tabs::TabModel tabModel;
    std::array<juce::TextButton, tabs::tabCount> keys;
    std::array<juce::TextButton, tabs::subCount> subKeys;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(TabBar)
};

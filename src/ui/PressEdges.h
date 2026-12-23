// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

#include <functional>

// A key that acts while it is held (CUE's preview): tells its press and its release, each once. HoldKey is the other
// thing: a click, and something else after a hold time. The release comes whatever ends the press: the finger goes up
// or leaves the key, the key is disabled or hidden, or its row is (a page change; JUCE tells the key nothing about
// that, so the row calls check() from its visibilityChanged).
class PressEdges
{
public:
    explicit PressEdges(juce::Button& watched) : key(watched)
    {
        key.onStateChange = [this] { check(); };
    }
    ~PressEdges() { key.onStateChange = nullptr; }

    std::function<void(bool down)> onEdge;

    void check()
    {
        const auto* row = key.getParentComponent();
        const auto now = key.isDown() && key.isVisible() && row != nullptr && row->isVisible();
        if (now == down)
            return;
        down = now;
        if (onEdge)
            onEdge(down);
    }

private:
    juce::Button& key;
    bool down = false;

    JUCE_DECLARE_NON_COPYABLE(PressEdges)
};

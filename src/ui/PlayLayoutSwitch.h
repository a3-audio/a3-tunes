// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "PlayLayout.h"

#include <juce_gui_basics/juce_gui_basics.h>

#include <array>
#include <functional>
#include <memory>

// DECKS | SPLIT | BROWSE: three keys side by side in the tab row, right of the tabs and left of
// MAIN, BOOTH and PHONES, on the PLAY page only (mockup tunes-rekordbox-2026-12-08). The lit key is
// the layout shown; a press of another tells the window (onChange). Sizes are shares of the row; the
// keys' letters are a little smaller than the tabs', so the row keeps every tab's word at 1366x768.
class PlayLayoutSwitch : public juce::Component
{
public:
    PlayLayoutSwitch();
    ~PlayLayoutSwitch() override;

    // A press: lights `layout` and tells onChange, unless it is lit already.
    void select(PlayLayout);
    // Lights `layout` without telling anyone (the saved layout at start).
    void show(PlayLayout);
    PlayLayout layout() const { return shown; }
    const juce::TextButton& key(PlayLayout) const;
    std::function<void(PlayLayout)> onChange;

    // The width the three keys want in a row this high.
    static int widthFor(int rowHeight);

    void resized() override;

private:
    void light();

    class KeyLook;

    PlayLayout shown = PlayLayout::decks;
    std::unique_ptr<KeyLook> look; // before the keys that use it: it goes last
    std::array<juce::TextButton, playlayout::all.size()> keys;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(PlayLayoutSwitch)
};

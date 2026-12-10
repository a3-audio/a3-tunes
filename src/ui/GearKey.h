// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

// The gear key at the right end of the window's key row (mockup play-mirrored, 2026-12-09): it opens the
// Settings window, as MENU did. A key like the tab keys, a gear drawn on it (a path, not a font's glyph,
// so it shows whatever fonts the machine has). Its sizes are shares of its side.
class GearKey : public juce::Button
{
public:
    GearKey();

    void paintButton(juce::Graphics&, bool highlighted, bool down) override;
};

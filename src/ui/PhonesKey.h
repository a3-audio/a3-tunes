// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

// A channel's headphone key: a headphone drawn on a key (a path, as the gear's), since CUE is the deck's own key. Lit
// while its toggle state is set, in the neutral of "on". Its sizes are shares of its height.
class PhonesKey : public juce::Button
{
public:
    explicit PhonesKey(const juce::String& name);

    void paintButton(juce::Graphics&, bool highlighted, bool down) override;
};

// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "Quantize.h"

#include <juce_gui_basics/juce_gui_basics.h>

// The header's QUANTIZE key and its resolution beside it (mockup tunes-edit-3d, 2026-12-12: `SHIFT QUANTIZE 1/16`):
// the key switches the window's Quantize and is lit while it is on; the box chooses the step. Both show the
// model whoever changed it. Widths are shares of the row's height, as the SHIFT key's.
class QuantizeKeys : public juce::Component, private Quantize::Listener
{
public:
    // The model outlives the keys (the window holds both).
    explicit QuantizeKeys(Quantize&);
    ~QuantizeKeys() override;

    // The width the key, the gap and the box want in a row of this height.
    static int widthFor(int rowHeight);

    juce::TextButton& key() { return quantizeKey; }
    juce::ComboBox& resolution() { return stepBox; }

    void resized() override;

private:
    void quantizeChanged() override { show(); }
    void show();

    Quantize& quantize;
    juce::TextButton quantizeKey{"QUANTIZE"};
    juce::ComboBox stepBox;

    JUCE_DECLARE_NON_COPYABLE(QuantizeKeys)
};

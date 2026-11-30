// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
// The bar over the strip while an original-only track shows: it says the track has no stems yet
// and holds "Separate stems...", grey until the separation job exists (the separator in the
// package, Plan 13.6, and the job, Plan 15.3). The key is there now so the layout does not move
// when it comes.
#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

class OriginalOnlyBar : public juce::Component
{
public:
    OriginalOnlyBar();

    juce::String text() const { return message.getText(); }
    juce::String separateHint() const { return hint.getText(); }
    bool separateEnabled() const { return separateButton.isEnabled(); }
    // Not const: JUCE's getTooltip is not.
    juce::String separateTooltip() { return separateButton.getTooltip(); }
    juce::String separateText() const { return separateButton.getButtonText(); }
    // What a click does, callable from a test: nothing while the key is grey.
    void pressSeparate();
    // Called by a press while the key is enabled; nothing sets the key enabled yet.
    std::function<void()> onSeparate;

    void paint(juce::Graphics&) override;
    void resized() override;

private:
    juce::Label message;
    juce::Label hint;
    juce::TextButton separateButton{"Separate stems..."};

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(OriginalOnlyBar)
};

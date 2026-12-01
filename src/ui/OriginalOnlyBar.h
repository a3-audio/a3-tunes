// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
// The bar over the strip while an original-only track shows, or while a separation runs: what the
// track lacks and the key that separates it, then the job's stage with an indeterminate progress
// bar (the job reports stages, not fractions) and the elapsed time, with Cancel in the key's place;
// then what went wrong, in plain words, with the key back for another try.
// All sizes follow the bar's own height; the key is as wide as its text, the hint and the progress
// bar take a share of the width up to a cap in bar heights, so a wide window does not stretch them.
#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

class OriginalOnlyBar : public juce::Component
{
public:
    enum class Mode
    {
        ready,       // the key separates the shown track
        unavailable, // the key is grey; the hint says why
        running,     // a job runs: stage, progress bar, elapsed time, Cancel
        failed       // the last job failed or was cancelled; the key is back
    };

    OriginalOnlyBar();

    void showReady(const juce::String& message, const juce::String& hint);
    void showUnavailable(const juce::String& message, const juce::String& reason);
    void showRunning(const juce::String& message, const juce::String& elapsed);
    void showFailed(const juce::String& message, const juce::String& hint, bool canRetry);

    Mode mode() const { return current; }
    juce::String text() const { return message.getText(); }
    juce::String separateHint() const { return hint.getText(); }
    bool separateEnabled() const { return separateButton.isEnabled(); }
    // Not const: JUCE's getTooltip is not.
    juce::String separateTooltip() { return separateButton.getTooltip(); }
    juce::String separateText() const { return separateButton.getButtonText(); }
    bool progressShown() const { return progress.isVisible(); }

    // What a click does, callable from a test: Cancel while a job runs, else Separate; nothing
    // while the key is grey.
    void pressSeparate();
    std::function<void()> onSeparate;
    std::function<void()> onCancel;

    // The parts' places, for the layout tests.
    juce::Rectangle<int> keyBounds() const { return separateButton.getBounds(); }
    juce::Rectangle<int> hintBounds() const { return hint.getBounds(); }
    juce::Rectangle<int> messageBounds() const { return message.getBounds(); }
    juce::Rectangle<int> progressBounds() const { return progress.getBounds(); }
    // The key's text at the key's font, plus its padding: the key is never narrower.
    int keyWidthNeeded() const;

    void paint(juce::Graphics&) override;
    void resized() override;

private:
    void setKey(const juce::String& text, bool enabled, const juce::String& tooltip);

    Mode current = Mode::unavailable;
    double indeterminate = -1.0; // ProgressBar reads it: below 0 is its moving "busy" stripe
    juce::Label message;
    juce::Label hint;
    juce::ProgressBar progress{indeterminate};
    juce::TextButton separateButton{"Separate stems..."};

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(OriginalOnlyBar)
};

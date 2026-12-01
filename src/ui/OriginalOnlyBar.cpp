// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "OriginalOnlyBar.h"

#include "Palette.h"

namespace
{
const juce::String separateKeyText = "Separate stems...";
const juce::String cancelKeyText = "Cancel";
// Shares of the bar's own height.
constexpr float insetShare = 0.15f;      // around and between the parts
constexpr float textHeightShare = 0.45f; // the message's and the hint's type
// Shares of the bar's width, each capped in bar heights so a wide window does not stretch it.
constexpr float hintWidthShare = 0.24f;
constexpr float hintCapHeights = 14.0f;
constexpr float progressWidthShare = 0.12f;
constexpr float progressCapHeights = 6.0f;
constexpr float progressHeightShare = 0.5f; // of the row the parts take
} // namespace

OriginalOnlyBar::OriginalOnlyBar()
{
    message.setColour(juce::Label::textColourId, palette::text);
    addAndMakeVisible(message);
    hint.setColour(juce::Label::textColourId, palette::textDim);
    hint.setJustificationType(juce::Justification::centredRight);
    addAndMakeVisible(hint);
    progress.setPercentageDisplay(false);
    addChildComponent(progress);
    separateButton.onClick = [this] { pressSeparate(); };
    addAndMakeVisible(separateButton);
    showUnavailable("Original only.", {});
}

void OriginalOnlyBar::showReady(const juce::String& text, const juce::String& hintText)
{
    current = Mode::ready;
    message.setColour(juce::Label::textColourId, palette::text);
    message.setText(text, juce::dontSendNotification);
    hint.setText(hintText, juce::dontSendNotification);
    setKey(separateKeyText, true, hintText);
}

void OriginalOnlyBar::showUnavailable(const juce::String& text, const juce::String& reason)
{
    current = Mode::unavailable;
    message.setColour(juce::Label::textColourId, palette::text);
    message.setText(text, juce::dontSendNotification);
    // Tunes' tooltip shows nothing on a disabled key: the reason is written too.
    hint.setText(reason, juce::dontSendNotification);
    setKey(separateKeyText, false, reason);
}

void OriginalOnlyBar::showRunning(const juce::String& text, const juce::String& elapsed)
{
    current = Mode::running;
    message.setColour(juce::Label::textColourId, palette::text);
    message.setText(text, juce::dontSendNotification);
    hint.setText(elapsed, juce::dontSendNotification);
    setKey(cancelKeyText, true, "Stops the separation; the server's job is deleted");
}

void OriginalOnlyBar::showFailed(const juce::String& text, const juce::String& hintText, bool canRetry)
{
    current = Mode::failed;
    message.setColour(juce::Label::textColourId, palette::selected);
    message.setText(text, juce::dontSendNotification);
    hint.setText(hintText, juce::dontSendNotification);
    setKey(separateKeyText, canRetry, text);
}

void OriginalOnlyBar::setKey(const juce::String& text, bool enabled, const juce::String& tooltip)
{
    separateButton.setButtonText(text);
    separateButton.setEnabled(enabled);
    separateButton.setTooltip(tooltip);
    const auto running = current == Mode::running;
    if (progress.isVisible() != running)
    {
        progress.setVisible(running);
        resized();
    }
}

void OriginalOnlyBar::pressSeparate()
{
    if (!separateButton.isEnabled())
        return;
    if (current == Mode::running)
    {
        if (onCancel)
            onCancel();
        return;
    }
    if (onSeparate)
        onSeparate();
}

int OriginalOnlyBar::keyWidthNeeded() const
{
    const auto inset = juce::roundToInt((float)getHeight() * insetShare);
    const auto keyHeight = getHeight() - 2 * inset;
    // The look and feel's own key type: min(16, 0.6 of the key's height).
    const juce::Font font(juce::FontOptions(std::min(16.0f, (float)keyHeight * 0.6f)));
    const auto widest = std::max(juce::GlyphArrangement::getStringWidth(font, separateKeyText),
                                 juce::GlyphArrangement::getStringWidth(font, cancelKeyText));
    return juce::roundToInt(widest) + keyHeight; // half a key height of padding on each side
}

void OriginalOnlyBar::paint(juce::Graphics& g)
{
    g.fillAll(palette::panel);
    g.setColour(palette::outline);
    g.drawHorizontalLine(getHeight() - 1, 0.0f, (float)getWidth());
}

void OriginalOnlyBar::resized()
{
    const auto height = (float)getHeight();
    const auto width = (float)getWidth();
    const auto inset = juce::roundToInt(height * insetShare);
    const juce::FontOptions type(height * textHeightShare);
    message.setFont(type);
    hint.setFont(type);

    auto area = getLocalBounds().reduced(inset);
    separateButton.setBounds(area.removeFromRight(keyWidthNeeded()));
    area.removeFromRight(inset);
    hint.setBounds(area.removeFromRight(juce::roundToInt(std::min(width * hintWidthShare, height * hintCapHeights))));
    if (progress.isVisible())
    {
        area.removeFromRight(inset);
        auto bar = area.removeFromRight(juce::roundToInt(std::min(width * progressWidthShare, height * progressCapHeights)));
        progress.setBounds(bar.withSizeKeepingCentre(bar.getWidth(), juce::roundToInt((float)bar.getHeight() * progressHeightShare)));
        area.removeFromRight(inset);
    }
    message.setBounds(area);
}

// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "DeckHeader.h"

#include "Palette.h"

#include <cmath>

namespace
{
// Shares of the header's own size.
constexpr float letterWidthShare = 1.2f; // of the height
constexpr float keyWidthShare = 1.8f;    // of the height
constexpr float gapShare = 0.15f;        // of the height
constexpr float outlineShare = 0.05f;    // of the height
constexpr float textShare = 0.42f;       // of the height
constexpr float timeWidthShare = 0.22f;  // of the width left for the texts
constexpr float tempoWidthShare = 0.16f; // of the width left for the texts
constexpr float stackedColumnHeights = 2.9f; // the stacked column's width, in heights
constexpr float stackedTextShare = 0.3f;     // of the height
} // namespace

DeckHeader::DeckHeader(const juce::String& deckLetter) : letter(deckLetter)
{
    for (auto* label : {&title, &time, &tempo})
    {
        label->setInterceptsMouseClicks(false, false); // a click on the text selects the deck
        label->setColour(juce::Label::textColourId, palette::text);
        label->setMinimumHorizontalScale(0.6f);
        addAndMakeVisible(label);
    }
    time.setJustificationType(juce::Justification::centredRight);
    tempo.setJustificationType(juce::Justification::centredRight);
    tempo.setColour(juce::Label::textColourId, palette::textDim);
    playButton.setTooltip("Play or pause deck " + letter);
    cueButton.setTooltip("CUE: standing, sets the cue at the playhead; playing, back to the cue and stands");
    playButton.onClick = [this] { pressPlay(); };
    cueButton.onClick = [this] { pressCue(); };
    addAndMakeVisible(playButton);
    addAndMakeVisible(cueButton);
    setTooltip("Deck " + letter + ": click to select it");
    show({});
}

juce::String DeckHeader::clock(double seconds)
{
    const auto tenths = (long long)std::floor(std::max(0.0, seconds) * 10.0);
    const auto minutes = tenths / 600;
    const auto rest = tenths % 600;
    return juce::String(minutes) + ":" + juce::String(rest / 10).paddedLeft('0', 2) + "." + juce::String(rest % 10);
}

void DeckHeader::show(const Shown& shown)
{
    title.setText(shown.loaded ? shown.title : juce::String("empty"), juce::dontSendNotification);
    title.setColour(juce::Label::textColourId, shown.loaded ? palette::text : palette::textDim);
    time.setText(shown.loaded ? clock(shown.seconds) + " / " + clock(shown.lengthSeconds) : juce::String("-"),
                 juce::dontSendNotification);
    tempo.setText(shown.loaded && shown.bpm ? juce::String(*shown.bpm, 1) + " BPM" : juce::String("-"),
                  juce::dontSendNotification);
    playButton.setButtonText(shown.playing ? "PAUSE" : "PLAY");
    playButton.setEnabled(shown.loaded);
    cueButton.setEnabled(shown.loaded);
}

void DeckHeader::setSelected(bool on)
{
    if (isSelected == on)
        return;
    isSelected = on;
    repaint();
}

void DeckHeader::pressPlay()
{
    if (onPlay)
        onPlay();
}

void DeckHeader::pressCue()
{
    if (onCue)
        onCue();
}

void DeckHeader::pressSelect()
{
    if (onSelect)
        onSelect();
}

void DeckHeader::clickAt(juce::Point<float> point)
{
    const auto at = point.roundToInt();
    if (playButton.getBounds().contains(at))
        return pressPlay();
    if (cueButton.getBounds().contains(at))
        return pressCue();
    pressSelect();
}

// The keys take their own clicks; this one only sees the rest of the header.
void DeckHeader::mouseDown(const juce::MouseEvent& event)
{
    clickAt(event.position);
}

void DeckHeader::paint(juce::Graphics& g)
{
    const auto bounds = getLocalBounds().toFloat();
    const auto height = bounds.getHeight();
    g.setColour(palette::panel);
    g.fillRect(bounds);
    if (isSelected)
    {
        g.setColour(palette::selected);
        g.drawRect(bounds, std::max(1.0f, height * outlineShare));
    }
    g.setColour(letter == "A" ? palette::deckA : palette::deckB); // the deck's colour; the outline marks the selection
    g.setFont(juce::FontOptions().withHeight(height * textShare * 1.3f));
    g.drawText(letter, bounds.withWidth(height * letterWidthShare), juce::Justification::centred);
}

void DeckHeader::setStacked(bool shouldStack)
{
    if (shouldStack == stacked)
        return;
    stacked = shouldStack;
    resized();
}

void DeckHeader::resized()
{
    auto area = getLocalBounds();
    const auto height = area.getHeight();
    const auto gap = juce::roundToInt((float)height * gapShare);
    area.reduce(gap, gap);
    area.removeFromLeft(juce::roundToInt((float)height * letterWidthShare) - gap);
    const auto keyWidth = juce::roundToInt((float)height * keyWidthShare);
    cueButton.setBounds(area.removeFromRight(keyWidth));
    area.removeFromRight(gap);
    playButton.setBounds(area.removeFromRight(keyWidth));
    area.removeFromRight(gap);
    const auto texts = area.getWidth();
    if (stacked)
    {
        auto column = area.removeFromRight(juce::roundToInt((float)height * stackedColumnHeights));
        time.setBounds(column.removeFromTop(column.getHeight() / 2));
        tempo.setBounds(column);
    }
    else
    {
        tempo.setBounds(area.removeFromRight(juce::roundToInt((float)texts * tempoWidthShare)));
        time.setBounds(area.removeFromRight(juce::roundToInt((float)texts * timeWidthShare)));
    }
    title.setBounds(area);
    title.setFont(juce::FontOptions().withHeight((float)height * textShare));
    const auto small = juce::FontOptions().withHeight((float)height * (stacked ? stackedTextShare : textShare));
    for (auto* label : {&time, &tempo})
        label->setFont(small);
}

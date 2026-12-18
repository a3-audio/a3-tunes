// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "TransportBar.h"

#include "Palette.h"

namespace
{
constexpr int modeGroup = 1;
// Shares of the bar's own size.
constexpr float buttonWidthShare = 0.09f; // of the width
constexpr float foldWidthShare = 0.16f;   // of the width: its label is longer
constexpr float gapShare = 0.2f;          // of the height
constexpr float textShare = 0.45f;        // of the height
constexpr float listenGapShare = 0.15f;   // between the LISTEN keys, of their height
constexpr int listenKeyCount = 4;
const char* const stemsTip = "Hear and show the stems (the strip's lanes, the 3D preview)";
const char* const originalTip = "Hear and show the original mix (no stems, no 3D preview)";
} // namespace

TransportBar::TransportBar()
{
    playButton.onClick = [this] { pressPlayPause(); };
    addAndMakeVisible(playButton);

    for (auto* button : {&stemsButton, &originalButton})
    {
        button->setClickingTogglesState(true);
        button->setRadioGroupId(modeGroup);
        button->setColour(juce::TextButton::buttonOnColourId, palette::selected);
        listenGroup.addAndMakeVisible(button);
    }
    stemsButton.setTooltip(stemsTip);
    originalButton.setTooltip(originalTip);
    stemsButton.setToggleState(true, juce::dontSendNotification);
    stemsButton.onClick = [this] { pressMode(StripMode::stems); };
    originalButton.onClick = [this] { pressMode(StripMode::original); };

    previewButton.setColour(juce::TextButton::buttonOnColourId, palette::selected);
    previewButton.setTooltip("3D preview: the stems where the events place them, on the phones or the speakers (Settings, OUTPUT)");
    previewButton.setToggleState(true, juce::dontSendNotification);
    previewButton.onClick = [this] { pressPreview(); };
    listenGroup.addAndMakeVisible(previewButton);
    previewModeButton.setTooltip("FULL: every stem 3D where the events place it, shots move it; DECK: as StemDeck "
                                 "plays it, a stem rests in the bed and only a shot lifts it");
    previewModeButton.onClick = [this] { pressPreviewMode(); };
    listenGroup.addAndMakeVisible(previewModeButton);
    addAndMakeVisible(listenGroup);

    settingsButton.setTooltip("Library folders, separation, the preview's defaults, phones or speakers (Ctrl+,)");
    settingsButton.onClick = [this] { pressSettings(); };
    addAndMakeVisible(settingsButton);

    foldButton.onClick = [this] { pressFold(); };
    addChildComponent(foldButton);

    outputLabel.setColour(juce::Label::textColourId, palette::textDim);
    outputLabel.setJustificationType(juce::Justification::centred);
    outputLabel.setMinimumHorizontalScale(0.7f);
    addAndMakeVisible(outputLabel);
    setOutput("PHONES", "Phones (binaural)");

    position.setColour(juce::Label::textColourId, palette::text);
    position.setJustificationType(juce::Justification::centredLeft);
    addAndMakeVisible(position);
    setPosition(0.0, 0.0, "-");
    setEnabledForTrack(false);
}

void TransportBar::setPlaying(bool isPlaying)
{
    if (isPlaying == playing)
        return;
    playing = isPlaying;
    playButton.setButtonText(playing ? "Pause" : "Play");
}

void TransportBar::setMode(StripMode mode)
{
    (mode == StripMode::original ? originalButton : stemsButton).setToggleState(true, juce::dontSendNotification);
}

void TransportBar::setPosition(double seconds, double lengthSeconds, const juce::String& barBeat)
{
    const auto text = clockText(seconds) + " / " + clockText(lengthSeconds) + "    bar " + barBeat;
    if (text != position.getText())
        position.setText(text, juce::dontSendNotification);
}

void TransportBar::setEnabledForTrack(bool hasTrack)
{
    playButton.setEnabled(hasTrack);
}

void TransportBar::pressPlayPause()
{
    if (onPlayPause)
        onPlayPause();
}

void TransportBar::pressMode(StripMode mode)
{
    setMode(mode);
    if (onMode)
        onMode(mode);
}

void TransportBar::setOutput(const juce::String& word, const juce::String& line)
{
    outputLabel.setText(word, juce::dontSendNotification);
    outputLabel.setTooltip("Heard on: " + line + " (change it in Settings, OUTPUT)");
}

// The output word sits in a frame: it reads as a state, not as a key.
void TransportBar::paint(juce::Graphics& g)
{
    g.fillAll(palette::panel);
    g.setColour(palette::outline);
    g.drawRect(outputLabel.getBounds(), 1);
}

void TransportBar::resized()
{
    auto area = getLocalBounds();
    const auto gap = juce::roundToInt((float)getHeight() * gapShare);
    area.reduce(gap, gap);
    const auto buttonWidth = juce::roundToInt((float)getWidth() * buttonWidthShare);
    playButton.setBounds(area.removeFromLeft(buttonWidth));
    area.removeFromLeft(gap);
    if (foldButton.isVisible())
    {
        foldButton.setBounds(area.removeFromLeft(juce::roundToInt((float)getWidth() * foldWidthShare)));
        area.removeFromLeft(gap);
    }
    settingsButton.setBounds(area.removeFromRight(buttonWidth));
    area.removeFromRight(gap);
    if (listenGroup.getParentComponent() == this)
    {
        const auto keyGap = juce::roundToInt((float)area.getHeight() * listenGapShare);
        listenGroup.setBounds(area.removeFromRight(buttonWidth * listenKeyCount + keyGap * (listenKeyCount - 1)));
        area.removeFromRight(gap);
    }
    outputLabel.setFont(juce::FontOptions((float)getHeight() * textShare * 0.8f));
    outputLabel.setBounds(area.removeFromRight(buttonWidth));
    area.removeFromRight(gap);
    position.setFont(juce::FontOptions((float)getHeight() * textShare));
    position.setBounds(area);
}

void TransportBar::keepListenKeys()
{
    if (listenGroup.getParentComponent() != this)
        addAndMakeVisible(listenGroup);
    listenGroup.setVisible(true);
    resized();
}

// The LISTEN keys left or came back: the position takes or gives their room.
void TransportBar::childrenChanged()
{
    resized();
}

void TransportBar::ListenGroup::resized()
{
    auto area = getLocalBounds();
    const auto gap = juce::roundToInt((float)getHeight() * listenGapShare);
    const auto width = (area.getWidth() - gap * (listenKeyCount - 1)) / listenKeyCount;
    for (auto* child : getChildren())
    {
        child->setBounds(area.removeFromLeft(width));
        area.removeFromLeft(gap);
    }
}

void TransportBar::pressSettings()
{
    if (onSettings)
        onSettings();
}

void TransportBar::setFoldShown(bool shown)
{
    foldButton.setVisible(shown);
    resized();
}

void TransportBar::pressFold()
{
    if (onFold)
        onFold();
}

void TransportBar::setPreviewOn(bool on)
{
    previewButton.setToggleState(on, juce::dontSendNotification);
}

void TransportBar::setPreviewEnabled(bool enabled)
{
    previewButton.setEnabled(enabled);
    previewModeButton.setEnabled(enabled);
}

void TransportBar::pressPreview()
{
    setPreviewOn(!showsPreviewOn());
    if (onPreview)
        onPreview(showsPreviewOn());
}

void TransportBar::setPreviewMode(PreviewMode mode)
{
    previewModeButton.setButtonText(mode == PreviewMode::deck ? "DECK" : "FULL");
}

PreviewMode TransportBar::shownPreviewMode() const
{
    return previewModeButton.getButtonText() == "DECK" ? PreviewMode::deck : PreviewMode::full;
}

void TransportBar::pressPreviewMode()
{
    setPreviewMode(shownPreviewMode() == PreviewMode::full ? PreviewMode::deck : PreviewMode::full);
    if (onPreviewMode)
        onPreviewMode(shownPreviewMode());
}

void TransportBar::setOriginalAvailable(bool available)
{
    originalButton.setEnabled(available);
    originalButton.setTooltip(available ? juce::String(originalTip) : "Built from its stems: this set has no original");
}

void TransportBar::setStemsAvailable(bool available)
{
    stemsButton.setEnabled(available);
    stemsButton.setTooltip(available ? juce::String(stemsTip) : "This track has no stems: only its original plays");
}

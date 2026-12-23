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
constexpr float textShare = 0.42f;       // of the height
constexpr float timeWidthShare = 0.22f;  // of the width left for the texts
constexpr float tempoWidthShare = 0.16f; // of the width left for the texts
constexpr float stackedColumnHeights = 2.9f; // the stacked column's width, in heights
constexpr float stackedTextShare = 0.3f;     // of the height
constexpr float titleBarTimeShare = 0.38f;   // the title bar's time and bar, of the width the letter leaves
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
    cueButton.setTooltip("CUE (X on the selected deck): paused, sets the cue at the playhead; on the cue, "
                         "plays while held; playing, back to the cue and stands");
    decklamps::setUp(playButton, cueButton);
    playButton.onClick = [this] { pressPlay(); };
    cueEdges.onEdge = [this](bool down) {
        if (onCue)
            onCue(down);
    };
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

juce::String DeckHeader::barText(double beat)
{
    const auto whole = (long long)std::floor(std::max(0.0, beat));
    return "bar " + juce::String(whole / 4 + 1) + "." + juce::String(whole % 4 + 1);
}

juce::Rectangle<int> DeckHeader::letterArea() const
{
    const auto width = juce::roundToInt((float)getHeight() * letterWidthShare);
    return {mirrored ? getWidth() - width : 0, 0, width, getHeight()};
}

void DeckHeader::setTitleBar(bool on)
{
    if (titleBar == on)
        return;
    titleBar = on;
    for (auto* c : std::initializer_list<juce::Component*>{&playButton, &cueButton, &tempo})
        c->setVisible(!on);
    time.setColour(juce::Label::textColourId, on ? palette::textDim : palette::text);
    show(last);
    resized();
}

void DeckHeader::setMirrored(bool on)
{
    if (mirrored == on)
        return;
    mirrored = on;
    title.setJustificationType(on ? juce::Justification::centredRight : juce::Justification::centredLeft);
    time.setJustificationType(on ? juce::Justification::centredLeft : juce::Justification::centredRight);
    resized();
    repaint();
}

void DeckHeader::show(const Shown& shown)
{
    last = shown;
    title.setText(shown.loaded ? shown.title : juce::String("empty"), juce::dontSendNotification);
    title.setColour(juce::Label::textColourId, shown.loaded ? palette::text : palette::textDim);
    auto timeText = shown.loaded ? clock(shown.seconds) + " / " + clock(shown.lengthSeconds) : juce::String("-");
    if (titleBar && shown.loaded && shown.beat)
        timeText << " " << juce::String::charToString((juce::juce_wchar)0x00b7) << " " << barText(*shown.beat);
    time.setText(timeText, juce::dontSendNotification);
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
    if (!onCue)
        return;
    onCue(true);
    onCue(false);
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
    if (titleBar) // in the deck bar the window's tile shows through
    {
        g.setColour(palette::panel);
        g.fillRect(bounds);
    }
    g.setColour(letter == "A" ? palette::deckA : palette::deckB); // the deck's colour
    g.setFont(juce::FontOptions().withHeight(height * textShare * 1.3f));
    g.drawText(letter, letterArea().toFloat(), juce::Justification::centred);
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
    if (titleBar)
        return layTitleBar(area, height, gap);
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

// The title bar: the letter at the outer end, the title from it, time / length and the bar towards the middle.
void DeckHeader::layTitleBar(juce::Rectangle<int> area, int height, int gap)
{
    area.reduce(gap, gap);
    const auto letterWidth = juce::roundToInt((float)height * letterWidthShare) - gap;
    if (mirrored)
        area.removeFromRight(letterWidth);
    else
        area.removeFromLeft(letterWidth);
    const auto timeWidth = juce::roundToInt((float)area.getWidth() * titleBarTimeShare);
    time.setBounds(mirrored ? area.removeFromLeft(timeWidth) : area.removeFromRight(timeWidth));
    title.setBounds(area);
    title.setFont(juce::FontOptions().withHeight((float)height * textShare).withStyle("Bold"));
    time.setFont(juce::FontOptions().withHeight((float)height * stackedTextShare * 1.2f));
}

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
// The title bar's letters and the time's line, of its height; the bar's line takes the rest.
constexpr float titleBarTempoShare = 0.32f, titleBarTimeShare = 0.36f, titleBarBarShare = 0.28f, timeLineShare = 0.6f;

juce::Colour deckColour(const juce::String& letter) { return letter == "A" ? palette::deckA : palette::deckB; }
} // namespace

DeckHeader::DeckHeader(const juce::String& deckLetter) : letter(deckLetter), mode(deckColour(deckLetter))
{
    for (auto* label : {&title, &time, &tempo, &bar})
    {
        label->setInterceptsMouseClicks(false, false); // a click on the text selects the deck
        label->setColour(juce::Label::textColourId, palette::text);
        label->setMinimumHorizontalScale(0.6f);
        addAndMakeVisible(label);
    }
    for (auto* label : {&tempo, &bar})
        label->setColour(juce::Label::textColourId, palette::textDim);
    bar.setVisible(false);
    alignTexts();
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
    mode.setName(letter + " S|O");
    mode.onClick = [this] {
        if (onMode)
            onMode(mode.getToggleState() ? StripMode::stems : StripMode::original);
    };
    addChildComponent(mode);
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
    if (titleBar)
        return parts.letter;
    const auto width = juce::roundToInt((float)getHeight() * letterWidthShare);
    return {mirrored ? getWidth() - width : 0, 0, width, getHeight()};
}

void DeckHeader::setTitleBar(bool on)
{
    if (titleBar == on)
        return;
    titleBar = on;
    for (auto* key : {&playButton, &cueButton})
        key->setVisible(!on);
    bar.setVisible(on);
    mode.setVisible(on);
    alignTexts();
    show(last);
    resized();
    repaint();
}

void DeckHeader::setTitleParts(const dualview::TitleParts& own)
{
    parts = own;
    resized();
    repaint();
}

void DeckHeader::showMode(bool loaded, bool stemsAvailable, StripMode playing)
{
    mode.setToggleState(playing == StripMode::original, juce::dontSendNotification);
    mode.setEnabled(loaded && stemsAvailable);
}

// Deck A reads left to right, deck B is its mirror image. In the title bar the time starts where the middle does, the
// tempo ends before it; elsewhere both stand at the inner end.
void DeckHeader::alignTexts()
{
    const auto outer = mirrored ? juce::Justification::centredRight : juce::Justification::centredLeft;
    const auto inner = mirrored ? juce::Justification::centredLeft : juce::Justification::centredRight;
    title.setJustificationType(outer);
    tempo.setJustificationType(titleBar ? inner : juce::Justification::centredRight);
    time.setJustificationType(titleBar ? outer : inner);
    bar.setJustificationType(outer);
    // The title bar's parts are the layout's to a pixel; elsewhere a label keeps JUCE's own border.
    const auto border = titleBar ? juce::BorderSize<int>() : juce::BorderSize<int>(1, 5, 1, 5);
    for (auto* label : {&title, &time, &tempo, &bar})
        label->setBorderSize(border);
}

void DeckHeader::setMirrored(bool on)
{
    if (mirrored == on)
        return;
    mirrored = on;
    alignTexts();
    resized();
    repaint();
}

void DeckHeader::show(const Shown& shown)
{
    last = shown;
    title.setText(shown.loaded ? shown.title : juce::String("empty"), juce::dontSendNotification);
    title.setColour(juce::Label::textColourId, shown.loaded ? palette::text : palette::textDim);
    time.setText(shown.loaded ? clock(shown.seconds) + " / " + clock(shown.lengthSeconds) : juce::String("-"),
                 juce::dontSendNotification);
    bar.setText(shown.loaded && shown.beat ? barText(*shown.beat) : juce::String(), juce::dontSendNotification);
    auto tempoText = shown.loaded && shown.bpm ? juce::String(*shown.bpm, 1) + " BPM" : juce::String("-");
    if (titleBar && shown.loaded)
        tempoText << "  " << shown.tempoChange;
    tempo.setText(tempoText.trimEnd(), juce::dontSendNotification);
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
    g.setColour(deckColour(letter));
    g.setFont(juce::FontOptions().withHeight((float)getHeight() * textShare * 1.3f));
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
        return layTitleBar();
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

void DeckHeader::layTitleBar()
{
    const auto height = (float)getHeight();
    title.setBounds(parts.name);
    tempo.setBounds(parts.tempo);
    auto clockArea = parts.time;
    time.setBounds(clockArea.removeFromTop(juce::roundToInt((float)clockArea.getHeight() * timeLineShare)));
    bar.setBounds(clockArea);
    mode.setBounds(parts.modes);
    title.setFont(juce::FontOptions().withHeight(height * textShare).withStyle("Bold"));
    tempo.setFont(juce::FontOptions().withHeight(height * titleBarTempoShare));
    time.setFont(juce::FontOptions().withHeight(height * titleBarTimeShare));
    bar.setFont(juce::FontOptions().withHeight(height * titleBarBarShare));
}

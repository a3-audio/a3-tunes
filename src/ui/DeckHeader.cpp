// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "DeckHeader.h"

#include "Palette.h"

#include <cmath>
#include <utility>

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
constexpr float titleBarTempoShare = 0.32f, titleBarTimeShare = 0.52f, titleBarBarShare = 0.28f, timeLineShare = 0.6f;
constexpr float sideTimeShare = 0.46f; // of the lower line: the small time, then the bar
// Without the title bar: the two times one over the other, or beside each other in the stacked column.
constexpr float largeTimeShare = 0.5f, smallTimeShare = 0.32f, stackedSideShare = 0.45f, stackedSideTextShare = 0.24f;
constexpr float endDarkAlpha = 0.3f; // the dark half of the end warning's blink: still readable

juce::Colour deckColour(const juce::String& letter) { return letter == "A" ? palette::deckA : palette::deckB; }
} // namespace

DeckHeader::DeckHeader(const juce::String& deckLetter) : letter(deckLetter), mode(deckColour(deckLetter))
{
    for (auto* label : {&title, &time, &sideTime, &tempo, &bar})
    {
        label->setInterceptsMouseClicks(false, false); // a click on the text is the header's
        label->setColour(juce::Label::textColourId, palette::text);
        label->setMinimumHorizontalScale(0.6f);
        addAndMakeVisible(label);
    }
    for (auto* label : {&sideTime, &tempo, &bar})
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
    for (auto* label : {&time, &sideTime})
        label->setJustificationType(titleBar ? outer : inner);
    bar.setJustificationType(outer);
    // The title bar's parts are the layout's to a pixel; elsewhere a label keeps JUCE's own border.
    const auto border = titleBar ? juce::BorderSize<int>() : juce::BorderSize<int>(1, 5, 1, 5);
    for (auto* label : {&title, &time, &sideTime, &tempo, &bar})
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
    const auto remains = shown.timeMode == decktime::Mode::remain;
    const auto elapsedText = clock(shown.seconds), remainingText = "-" + clock(shown.remainingSeconds);
    time.setText(!shown.loaded ? juce::String("-") : remains ? remainingText : elapsedText, juce::dontSendNotification);
    sideTime.setText(!shown.loaded ? juce::String() : remains ? elapsedText : remainingText, juce::dontSendNotification);
    bar.setText(shown.loaded && shown.beat ? barText(*shown.beat) : juce::String(), juce::dontSendNotification);
    auto tempoText = shown.loaded && shown.bpm ? juce::String(*shown.bpm, 1) + " BPM" : juce::String("-");
    if (titleBar && shown.loaded)
        tempoText << "  " << shown.tempoChange;
    tempo.setText(tempoText.trimEnd(), juce::dontSendNotification);
    playButton.setButtonText(shown.playing ? "PAUSE" : "PLAY");
    playButton.setEnabled(shown.loaded);
    cueButton.setEnabled(shown.loaded);
}

void DeckHeader::showLamps(const DeckLamps& lamps)
{
    decklamps::show(lamps, playButton, cueButton);
    const auto dark = lamps.endBlinks() && !lamps.beatOn;
    const auto warning = dark ? palette::endWarning.withAlpha(endDarkAlpha) : palette::endWarning;
    // One colour a label and refresh: a colour that stays repaints nothing.
    const auto colourOf = [&](juce::Label& label, juce::Colour own) {
        return lamps.end != decktime::Warning::none && &label == &remainingLabel() ? warning : own;
    };
    time.setColour(juce::Label::textColourId, colourOf(time, palette::text));
    sideTime.setColour(juce::Label::textColourId, colourOf(sideTime, palette::textDim));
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
    if (timeArea.contains(at))
    {
        if (onTimeTap)
            onTimeTap();
        return;
    }
    pressSelect();
}

// The keys take their own clicks; this one only sees the rest of the header. The time swaps on the release, once for
// both presses of a touch (X delivers it again as the pointer), as a key does.
void DeckHeader::mouseDown(const juce::MouseEvent& event)
{
    timePressed = timeArea.contains(event.getPosition());
    if (!timePressed)
        clickAt(event.position);
}

void DeckHeader::mouseUp(const juce::MouseEvent& event)
{
    if (std::exchange(timePressed, false) && timeArea.contains(event.getPosition()))
        clickAt(event.position);
}

juce::String DeckHeader::getTooltip()
{
    if (!last.loaded || !timeArea.contains(getMouseXYRelative()))
        return SettableTooltipClient::getTooltip();
    return "Remaining and elapsed time of " + clock(last.lengthSeconds) + ": click to swap them";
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
        timeArea = column.removeFromTop(column.getHeight() / 2);
        tempo.setBounds(column);
        auto times = timeArea;
        sideTime.setBounds(times.removeFromRight(juce::roundToInt((float)times.getWidth() * stackedSideShare)));
        time.setBounds(times);
    }
    else
    {
        tempo.setBounds(area.removeFromRight(juce::roundToInt((float)texts * tempoWidthShare)));
        timeArea = area.removeFromRight(juce::roundToInt((float)texts * timeWidthShare));
        auto times = timeArea;
        time.setBounds(times.removeFromTop(juce::roundToInt((float)times.getHeight() * timeLineShare)));
        sideTime.setBounds(times);
    }
    title.setBounds(area);
    title.setFont(juce::FontOptions().withHeight((float)height * textShare));
    tempo.setFont(juce::FontOptions().withHeight((float)height * (stacked ? stackedTextShare : textShare)));
    time.setFont(juce::FontOptions().withHeight((float)height * (stacked ? stackedTextShare : largeTimeShare)));
    sideTime.setFont(juce::FontOptions().withHeight((float)height * (stacked ? stackedSideTextShare : smallTimeShare)));
}

void DeckHeader::layTitleBar()
{
    const auto height = (float)getHeight();
    title.setBounds(parts.name);
    tempo.setBounds(parts.tempo);
    timeArea = parts.time;
    auto clockArea = timeArea;
    time.setBounds(clockArea.removeFromTop(juce::roundToInt((float)clockArea.getHeight() * timeLineShare)));
    const auto sideWidth = juce::roundToInt((float)clockArea.getWidth() * sideTimeShare);
    sideTime.setBounds(mirrored ? clockArea.removeFromRight(sideWidth) : clockArea.removeFromLeft(sideWidth));
    bar.setBounds(clockArea);
    mode.setBounds(parts.modes);
    title.setFont(juce::FontOptions().withHeight(height * textShare).withStyle("Bold"));
    tempo.setFont(juce::FontOptions().withHeight(height * titleBarTempoShare));
    time.setFont(juce::FontOptions().withHeight(height * titleBarTimeShare));
    for (auto* label : {&sideTime, &bar})
        label->setFont(juce::FontOptions().withHeight(height * titleBarBarShare));
}

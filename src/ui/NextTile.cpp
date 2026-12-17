// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "NextTile.h"

#include "Palette.h"

namespace
{
// In the body: the count line, NEXT, PREV (the mockup's 96 and 56 against a 40 key).
constexpr float nextKeys = 2.4f, prevKeys = 1.4f;
constexpr float nextLetterShare = 1.4f; // NEXT's letters against PREV's
constexpr float countFontShare = 0.85f;  // of the foot line's height
} // namespace

NextTile::NextTile()
{
    nextButton.setButtonText(juce::String::fromUTF8("NEXT \xe2\x96\xb6"));
    prevButton.setButtonText(juce::String::fromUTF8("\xe2\x97\x80 PREV"));
    nextButton.setTooltip("Select the next event: the one after the selected, in time");
    prevButton.setTooltip("Select the event before the selected one");
    nextButton.onClick = [this] {
        if (onNext)
            onNext();
    };
    prevButton.onClick = [this] {
        if (onPrev)
            onPrev();
    };
    for (auto* key : {&nextButton, &prevButton})
    {
        key->setWantsKeyboardFocus(false);
        key->setColour(juce::TextButton::buttonColourId, palette::key);
        key->setColour(juce::TextButton::textColourOffId, palette::text);
        addAndMakeVisible(key);
    }
    // NEXT is the tile's big light key (the mockup's): the text colour as its face.
    nextButton.setColour(juce::TextButton::buttonColourId, palette::text);
    nextButton.setColour(juce::TextButton::textColourOffId, palette::background);
    nextButton.setLookAndFeel(&nextLook);
    prevButton.setLookAndFeel(&keyLook);
    show({});
}

NextTile::~NextTile()
{
    nextButton.setLookAndFeel(nullptr);
    prevButton.setLookAndFeel(nullptr);
}

void NextTile::setKeys(const editpage::Keys& newKeys)
{
    keys = newKeys;
    resized();
    repaint();
}

void NextTile::show(const Shown& shown)
{
    last = shown;
    nextButton.setEnabled(shown.canNext);
    prevButton.setEnabled(shown.canPrev);
    repaint();
}

void NextTile::paint(juce::Graphics& g)
{
    editpage::paintTile(g, getLocalBounds(), keys, "7", "NEXT");
    g.setColour(palette::textDim);
    g.setFont(juce::FontOptions((float)keys.foot * countFontShare));
    g.drawFittedText(last.count, countArea, juce::Justification::centredLeft, 1, 0.7f);
    editpage::paintFoot(g, getLocalBounds(), keys, last.next);
}

void NextTile::resized()
{
    if (keys.height <= 0)
        return;
    auto body = editpage::tileBody(getLocalBounds(), keys).withTrimmedBottom(keys.foot + keys.gap);
    countArea = body.removeFromTop(keys.foot);
    body.removeFromTop(keys.gap);
    nextButton.setBounds(body.removeFromTop(juce::roundToInt(nextKeys * (float)keys.height)));
    body.removeFromTop(keys.gap);
    prevButton.setBounds(body.removeFromTop(std::min(body.getHeight(), juce::roundToInt(prevKeys * (float)keys.height))));
    keyLook.letterHeight = editpage::keyFont(keys, prevButton.getButtonText(), prevButton.getWidth()).getHeight();
    auto big = keys; // NEXT's letters as a taller key's, still fitting its width
    big.height = juce::roundToInt((float)keys.height * nextLetterShare);
    nextLook.letterHeight = editpage::keyFont(big, nextButton.getButtonText(), nextButton.getWidth()).getHeight();
    nextButton.repaint();
    prevButton.repaint();
}

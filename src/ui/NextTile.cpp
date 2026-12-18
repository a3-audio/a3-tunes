// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "NextTile.h"

#include "Palette.h"

namespace
{
// In the body: the count line, then NEXT over PREV, one size (feedback 2026-12-18: "7 buttons gleichgroß").
constexpr float countFontShare = 0.85f; // of the foot line's height
constexpr float letterShare = 1.4f;     // the keys' letters against a plain key's: they are taller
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
    nextButton.setLookAndFeel(&keyLook);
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
    editpage::paintTile(g, getLocalBounds(), keys, badge, "NEXT");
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
    const auto keyHeight = (body.getHeight() - keys.gap) / 2;
    nextButton.setBounds(body.removeFromTop(keyHeight));
    body.removeFromTop(keys.gap);
    prevButton.setBounds(body.removeFromTop(keyHeight));
    // One letter size for both, a taller key's, still fitting the wider word.
    const auto& wider = nextButton.getButtonText().length() >= prevButton.getButtonText().length() ? nextButton : prevButton;
    auto big = keys;
    big.height = juce::roundToInt((float)keys.height * letterShare);
    keyLook.letterHeight = editpage::keyFont(big, wider.getButtonText(), wider.getWidth()).getHeight();
    nextButton.repaint();
    prevButton.repaint();
}

// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "EditPage.h"

#include "Palette.h"

#include <algorithm>

namespace editpage
{
namespace
{
using Rect = juce::Rectangle<int>;

int linesOf(int line, float lines)
{
    return juce::roundToInt((float)line * lines);
}

constexpr float cornerOfGap = 0.8f;      // a box's corner, of the key gap
constexpr float captionFontShare = 0.75f; // of the caption column's width
constexpr float keyFontShare = 0.36f;     // of a key's height
constexpr float keyIndentShare = 1.2f;    // a key's indents, of its letters' height
constexpr float separatorShare = 0.8f;    // of a key's height

// The settings box: three rows of keys between the padding above and below.
int settingsHeight(const Keys& k)
{
    return settingsRows * k.height + (settingsRows - 1) * k.gap + 2 * k.padding;
}

// The HOTCUE tile: the caption's column, four pads and their gaps, the padding either side.
int hotcueWidth(const Keys& k)
{
    return 2 * k.padding + k.caption + k.gap + hotcueColumns * k.width + (hotcueColumns - 1) * k.gap;
}
} // namespace

Layout layoutFor(Rect page, int line)
{
    Layout l;
    l.gap = linesOf(line, gapLines);
    l.keys.height = linesOf(line, keyLines);
    l.keys.gap = std::max(1, linesOf(line, keyGapLines));
    l.keys.padding = std::max(l.keys.gap + 1, linesOf(line, paddingLines));
    l.keys.caption = linesOf(line, captionLines);
    l.keys.width = juce::roundToInt((float)page.getWidth() * keyWidthShare);
    l.barHeight = l.keys.height + 2 * l.keys.gap;

    auto body = page.reduced(l.gap, 0).withTrimmedBottom(l.gap);
    const auto deckRow = body.removeFromBottom(l.barHeight);
    const auto half = (deckRow.getWidth() - l.gap) / 2;
    l.deckBar[0] = deckRow.withWidth(half);
    l.deckBar[1] = deckRow.withLeft(deckRow.getRight() - half);
    body.removeFromBottom(l.gap);

    auto settingsRow = body.removeFromBottom(settingsHeight(l.keys));
    l.hotcue = settingsRow.removeFromRight(hotcueWidth(l.keys));
    settingsRow.removeFromRight(l.gap);
    l.settings = settingsRow;
    body.removeFromBottom(l.gap);
    l.toolbar = body.removeFromBottom(l.barHeight);
    body.removeFromBottom(l.gap);

    // The polar column: its share of the width, no wider than the sphere can be tall over its view bar.
    const auto room = std::max(0, body.getHeight() - l.barHeight - l.gap);
    auto column = body.removeFromLeft(std::min(juce::roundToInt((float)page.getWidth() * polarColumnShare), room));
    body.removeFromLeft(l.gap);
    l.viewBar = column.removeFromBottom(l.barHeight);
    column.removeFromBottom(l.gap);
    const auto side = std::min(column.getWidth(), column.getHeight());
    l.sphere = column.withSizeKeepingCentre(side, side);

    // The stem tile: the lanes and their controls, half as high as the polar column, from its top.
    body.setHeight(std::max(1, (l.viewBar.getBottom() - body.getY()) / 2));
    l.laneControls = body.removeFromLeft(juce::roundToInt((float)body.getWidth() * laneControlsShare));
    l.strip = body;
    return l;
}

void paintBox(juce::Graphics& g, Rect box, const Keys& keys, juce::Colour edge)
{
    const auto corner = (float)keys.gap * cornerOfGap;
    const auto area = box.toFloat().reduced(0.5f);
    g.setColour(palette::panel);
    g.fillRoundedRectangle(area, corner);
    g.setColour(edge);
    g.drawRoundedRectangle(area, corner, 1.0f);
}

void paintCaption(juce::Graphics& g, Rect column, const juce::String& text, const Keys& keys)
{
    juce::ignoreUnused(keys);
    const auto font = juce::FontOptions((float)column.getWidth() * captionFontShare, juce::Font::bold);
    g.setColour(palette::textDim);
    g.setFont(font);
    // Upwards: turned a quarter about the column's centre, written along its height.
    const auto centre = column.getCentre().toFloat();
    juce::Graphics::ScopedSaveState saved(g);
    g.addTransform(juce::AffineTransform::rotation(-juce::MathConstants<float>::halfPi, centre.x, centre.y));
    const auto along = juce::Rectangle<float>((float)column.getHeight(), (float)column.getWidth()).withCentre(centre);
    g.drawText(text, along, juce::Justification::centred, false);
}

void paintSeparator(juce::Graphics& g, Rect slot, const Keys& keys)
{
    const auto height = (float)keys.height * separatorShare;
    const auto x = (float)slot.getCentreX();
    const auto y = (float)slot.getCentreY() - height / 2.0f;
    g.setColour(palette::outline);
    g.fillRect(juce::Rectangle<float>(x, y, 1.0f, height));
}

juce::FontOptions keyFont(const Keys& keys, const juce::String& widest, int keyWidth)
{
    const juce::FontOptions own((float)keys.height * keyFontShare);
    const auto need = juce::GlyphArrangement::getStringWidth(juce::Font(own), widest) + own.getHeight() * keyIndentShare;
    if (need <= (float)keyWidth || need <= 0.0f)
        return own;
    return own.withHeight(own.getHeight() * (float)keyWidth / need);
}
juce::Font KeyLook::getTextButtonFont(juce::TextButton& key, int buttonHeight)
{
    const auto own = juce::LookAndFeel_V4::getTextButtonFont(key, buttonHeight);
    return letterHeight > 0.0f ? own.withHeight(letterHeight) : own;
}
} // namespace editpage

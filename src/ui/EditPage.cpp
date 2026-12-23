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

constexpr float badgeOfHead = 0.85f;  // the number's round badge, of the tile's head
constexpr float headFontShare = 0.5f; // the tile's name, of its head
constexpr float footFontShare = 0.85f; // the foot line's text, of its height
// The row's columns at 1920 (feedback 2026-12-18): 1 EVENT, as wide as START since its keys are pairs (at the mockup's
// 176 DUPLICATE shrank every key's letters at 1366); 2 START POSITION over 3 LENGTH (the mockup's START width);
// 4 AZIMUTH, with the 150 of the SPEED tile whose pot it took; 6 ELEVATION; 7 WIDTH, one pot as NEXT's keys are one
// column (2026-12-18); 8 NEXT. Each column's share of the row.
constexpr std::array<float, 6> columnWeights{236.0f, 236.0f, 330.0f + 150.0f, 330.0f, 150.0f, 150.0f};
constexpr std::array<Tile, 6> columnTiles{Tile::event, Tile::start, Tile::motion, Tile::height, Tile::width, Tile::next};

// A workflow tile: the head, the key rows each with a gap under it, the foot line, the padding above and below.
int workflowHeight(const Keys& k)
{
    return 2 * k.padding + k.head + tileKeyRows * (k.height + k.gap) + k.foot;
}

// The row cut into its columns by their weights, the last taking what rounding leaves; START POSITION's column is
// cut once more, START over LENGTH, half high each.
std::array<Rect, tiles> tilesOf(Rect row, int gap)
{
    float total = 0.0f;
    for (const auto w : columnWeights)
        total += w;
    const auto columns = columnWeights.size();
    const auto room = (float)(row.getWidth() - (int)(columns - 1) * gap);
    std::array<Rect, tiles> out;
    for (size_t i = 0; i < columns; ++i)
    {
        const auto width = i + 1 == columns ? row.getWidth() : juce::roundToInt(room * columnWeights[i] / total);
        out[(size_t)columnTiles[i]] = row.removeFromLeft(width);
        row.removeFromLeft(gap);
    }
    auto& start = out[(size_t)Tile::start];
    auto column = start;
    start = column.removeFromTop((column.getHeight() - gap) / 2);
    out[(size_t)Tile::length] = column.withTrimmedTop(gap);
    return out;
}
} // namespace

float keyShareFor(int pageHeight, int lineHeight)
{
    const auto ofReference = (float)pageHeight / ((float)lineHeight * referencePageLines);
    if (ofReference >= 1.0f)
        return 1.0f;
    return std::max(keysFloor, 1.0f - keysSlope * (1.0f - ofReference));
}

Layout layoutFor(Rect page, int line)
{
    Layout l;
    l.gap = linesOf(line, gapLines);
    const auto fullKey = linesOf(line, keyLines);
    const auto share = keyShareFor(page.getHeight(), line);
    l.keys.height = share < 1.0f ? linesOf(line, keyLines * share) : fullKey;
    if (l.keys.height < fullKey)
        l.keys.lettersGain = std::min(lettersGainLimit, (float)fullKey / (float)l.keys.height);
    l.keys.gap = std::max(1, linesOf(line, keyGapLines));
    l.keys.padding = std::max(l.keys.gap + 1, linesOf(line, paddingLines));
    l.keys.caption = linesOf(line, captionLines);
    l.keys.head = linesOf(line, tileHeadLines);
    l.keys.foot = linesOf(line, tileFootLines);
    l.keys.width = juce::roundToInt((float)page.getWidth() * keyWidthShare);
    l.barHeight = fullKey + 2 * l.keys.gap;

    auto body = page.reduced(l.gap, 0).withTrimmedBottom(l.gap);
    const auto deckRow = body.removeFromTop(l.barHeight);
    const auto half = (deckRow.getWidth() - l.gap) / 2;
    l.deckBar[0] = deckRow.withWidth(half);
    l.deckBar[1] = deckRow.withLeft(deckRow.getRight() - half);
    body.removeFromTop(l.gap);
    const auto navWidth = std::max(1, juce::roundToInt((float)l.keys.width * navKeyShare));
    for (int d = 0; d < decks; ++d)
    {
        auto ends = l.deckBar[d].reduced(l.keys.gap).removeFromRight(2 * navWidth + l.keys.gap);
        ends = ends.withSizeKeepingCentre(ends.getWidth(), l.keys.height);
        l.prevKey[d] = ends.removeFromLeft(navWidth);
        l.nextKey[d] = ends.removeFromRight(navWidth);
    }

    l.workflow = tilesOf(body.removeFromBottom(workflowHeight(l.keys)), l.gap);
    body.removeFromBottom(l.gap);

    // The lanes across the full width, their share of what is left; the viewers' row under them.
    auto lanes = body.removeFromTop(std::max(1, juce::roundToInt((float)(body.getHeight() - l.gap) * lanesShare)));
    body.removeFromTop(l.gap);
    l.laneControls = lanes.removeFromLeft(juce::roundToInt((float)lanes.getWidth() * laneControlsShare));
    l.strip = lanes;

    // TOP, SIDE, 3D as wide as each other, HOTCUES at their right with what they leave of its share.
    const auto hotcueWidth = juce::roundToInt((float)body.getWidth() * hotcueShare);
    const auto viewerWidth = (body.getWidth() - hotcueWidth - viewerCount * l.gap) / viewerCount;
    for (auto& viewer : l.viewers)
    {
        viewer = body.removeFromLeft(viewerWidth);
        body.removeFromLeft(l.gap);
    }
    l.hotcue = body;
    auto pads = tileBody(l.hotcue, l.keys);
    l.listen = pads.removeFromBottom(juce::roundToInt(listenKeys * (float)l.keys.height));
    pads.removeFromBottom(l.keys.gap);
    l.hotcuePads = pads;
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

void paintTile(juce::Graphics& g, Rect box, const Keys& keys, const juce::String& badge, const juce::String& name)
{
    paintBox(g, box, keys, palette::outline);
    auto head = box.reduced(keys.padding).removeFromTop(keys.head);
    const auto side = (float)keys.head * badgeOfHead;
    const auto badgeArea = head.removeFromLeft(keys.head).toFloat().withSizeKeepingCentre(side, side);
    head.removeFromLeft(keys.gap);
    g.setColour(palette::outline.brighter(0.15f));
    g.fillEllipse(badgeArea);
    const juce::FontOptions font((float)keys.head * headFontShare, juce::Font::bold);
    g.setFont(font);
    g.setColour(palette::text);
    g.drawText(badge, badgeArea, juce::Justification::centred, false);
    g.setColour(palette::textDim);
    g.drawText(name, head, juce::Justification::centredLeft, true);
}

Rect tileBody(Rect box, const Keys& keys)
{
    return box.reduced(keys.padding).withTrimmedTop(keys.head + keys.gap);
}

Rect tileFoot(Rect box, const Keys& keys)
{
    return box.reduced(keys.padding).removeFromBottom(keys.foot);
}

void paintFoot(juce::Graphics& g, Rect box, const Keys& keys, const juce::String& text)
{
    const auto foot = tileFoot(box, keys);
    g.setColour(palette::textDim);
    g.setFont(juce::FontOptions((float)foot.getHeight() * footFontShare));
    g.drawFittedText(text, foot, juce::Justification::centredLeft, 1, 0.7f);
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
    const juce::FontOptions own((float)keys.height * keyFontShare * keys.lettersGain);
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

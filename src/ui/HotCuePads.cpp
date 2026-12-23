// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "HotCuePads.h"

#include "CueFlag.h"
#include "DeckHeader.h"
#include "Palette.h"
#include "Surface.h"

#include <cmath>

namespace
{
// Shares of the row's own size.
constexpr float deleteWidthShare = 1.7f; // of a pad's width
constexpr float gapShare = 0.12f;        // of the height
constexpr float letterShare = 0.5f;      // of the height
constexpr float timeShare = 0.32f;       // of the height
constexpr float deleteLabelShare = 0.3f; // DELETE's label, of the height (a key's label, as the mockup's)
constexpr float deleteFill = 0.85f;      // the most of DELETE's width its label takes
constexpr float stackBelowShare = 1.8f;  // a pad narrower than this share of its height stacks letter over time
constexpr float compactBelowShare = 3.0f; // side by side, but tight: a low pad's letter and time move together
constexpr float stackedLetterShare = 0.55f; // of the height, the letter's part of a stacked pad

bool stacked(juce::Rectangle<int> pad)
{
    return (float)pad.getWidth() < (float)pad.getHeight() * stackBelowShare;
}

// Side by side, of the height: the letter's inset and width, the time's inset at the other end, the time's letters.
struct SideBySide
{
    float letterInset, letterWidth, timeInset, time;
};

SideBySide sideBySide(juce::Rectangle<int> pad)
{
    if ((float)pad.getWidth() < (float)pad.getHeight() * compactBelowShare)
        return {0.16f, 0.46f, 0.12f, 0.42f};
    return {0.3f, 0.6f, 0.25f, timeShare};
}
} // namespace

const juce::String deleteTip = "DELETE (Alt+Delete), then a pad, removes its cue";
const juce::String shiftTip = "SHIFT, then a pad, removes its cue";

HotCuePads::HotCuePads(const juce::String& deckLetter) : letter(deckLetter)
{
    showTooltip();
}

void HotCuePads::showTooltip()
{
    setTooltip("Deck " + letter + " hot cues A-H (Alt+1..8): an empty pad sets a cue at the playhead, a set pad jumps "
               "there and plays. " + (tileKeyWidth > 0 ? shiftTip : deleteTip));
}

void HotCuePads::show(const HotCues& hot, bool deckLoaded)
{
    for (int pad = 0; pad < HotCues::pads; ++pad)
        shown[(size_t)pad] = {hot.isSet(pad), hot.colourOf(pad), hot.timeOf(pad), hot.nameOf(pad)};
    deleteIsArmed = hot.deleteArmed();
    usable = deckLoaded;
    repaint();
}

juce::String HotCuePads::padTip(int pad) const
{
    if (pad < 0 || pad >= HotCues::pads || !shown[(size_t)pad].set || shown[(size_t)pad].name.isEmpty())
        return {};
    return HotCues::letter(pad) + ": " + shown[(size_t)pad].name;
}

// Over a named pad its name, elsewhere the row's tip.
juce::String HotCuePads::getTooltip()
{
    const auto at = getMouseXYRelative();
    for (int pad = 0; pad < HotCues::pads; ++pad)
        if (padArea(pad).contains(at))
            if (const auto tip = padTip(pad); tip.isNotEmpty())
                return tip;
    return juce::SettableTooltipClient::getTooltip();
}

juce::String HotCuePads::padText(int pad) const
{
    if (pad < 0 || pad >= HotCues::pads)
        return {};
    const auto& p = shown[(size_t)pad];
    return p.set ? HotCues::letter(pad) + " " + DeckHeader::clock(p.seconds).dropLastCharacters(2)
                 : HotCues::letter(pad);
}

void HotCuePads::pressPad(int pad)
{
    if (usable && onPad && pad >= 0 && pad < HotCues::pads)
        onPad(pad);
}

void HotCuePads::setTileGrid(int keyWidth, int padHeight, int gap)
{
    tileKeyWidth = keyWidth;
    tileKeyHeight = padHeight;
    tileGap = gap;
    tileColumns = 2;
    editKeys.reset();
    showTooltip();
    repaint();
}

void HotCuePads::setEditTile(const editpage::Keys& keys, juce::Rectangle<int> pads)
{
    tileColumns = editpage::hotcueColumns;
    tileGap = keys.gap;
    tileKeyWidth = std::max(1, (pads.getWidth() - (tileColumns - 1) * tileGap) / tileColumns);
    tileKeyHeight = std::max(1, (pads.getHeight() - (editpage::hotcueRows - 1) * tileGap) / editpage::hotcueRows);
    editKeys = keys;
    editPads = pads;
    showTooltip();
    repaint();
}

// Where the first pad sits: a gap in from the corner (LIVE's tile), or the pads' corner in EDIT's tile.
juce::Point<int> HotCuePads::tileOrigin() const
{
    if (!editKeys)
        return {tileGap, tileGap};
    return editPads.getPosition();
}

void HotCuePads::pressDelete()
{
    if (usable && onDelete && !tiled())
        onDelete();
}

int HotCuePads::partAt(juce::Point<float> point) const
{
    const auto at = point.roundToInt();
    for (int part = 0; part <= deleteKey; ++part)
        if (areaOf(part).contains(at))
            return part;
    return nothing;
}

juce::Rectangle<int> HotCuePads::areaOf(int part) const
{
    if (part == nothing)
        return {};
    return part == deleteKey ? deleteArea() : padArea(part);
}

void HotCuePads::clickAt(juce::Point<float> point)
{
    const auto part = partAt(point);
    if (part == deleteKey)
        return pressDelete();
    pressPad(part);
}

void HotCuePads::setPart(int& which, int part)
{
    if (which == part)
        return;
    repaint(areaOf(which));
    which = part;
    repaint(areaOf(which));
}

void HotCuePads::mouseDown(const juce::MouseEvent& event)
{
    setPart(held, partAt(event.position)); // before it acts: what it does may take a moment
    clickAt(event.position);
}

void HotCuePads::mouseUp(const juce::MouseEvent&)
{
    setPart(held, nothing);
}

void HotCuePads::mouseMove(const juce::MouseEvent& event)
{
    setPart(under, event.source.canHover() ? partAt(event.position) : nothing);
}

void HotCuePads::mouseExit(const juce::MouseEvent&)
{
    setPart(under, nothing);
}

// DELETE first, then the pads, all of the row's width: the pad is `padWidth` and DELETE a share more.
juce::Rectangle<int> HotCuePads::deleteArea() const
{
    if (tiled())
        return {};
    const auto gap = (float)getHeight() * gapShare;
    const auto unit = ((float)getWidth() - gap * (float)(HotCues::pads + 1)) / ((float)HotCues::pads + deleteWidthShare);
    const auto width = juce::roundToInt(unit * deleteWidthShare);
    return {mirrored ? getWidth() - width : 0, 0, width, getHeight()};
}

juce::Rectangle<int> HotCuePads::padArea(int pad) const
{
    if (tiled())
        return {tileOrigin().x + (pad % tileColumns) * (tileKeyWidth + tileGap),
                tileOrigin().y + (pad / tileColumns) * (tileKeyHeight + tileGap), tileKeyWidth, tileKeyHeight};
    const auto gap = (float)getHeight() * gapShare;
    const auto unit = ((float)getWidth() - gap * (float)(HotCues::pads + 1)) / ((float)HotCues::pads + deleteWidthShare);
    // DELETE is outermost: at the left on deck A, at the right on B (mirrored); the pads run A to H either way.
    const auto first = mirrored ? 0.0f : unit * deleteWidthShare + gap;
    const auto x = first + (float)pad * (unit + gap);
    return {juce::roundToInt(x), 0, juce::roundToInt(unit), getHeight()};
}

juce::Rectangle<int> HotCuePads::letterArea(int pad) const
{
    auto area = padArea(pad);
    const auto height = (float)area.getHeight();
    if (stacked(area))
        return area.removeFromTop(juce::roundToInt(height * stackedLetterShare));
    const auto shares = sideBySide(area);
    return area.withTrimmedLeft(juce::roundToInt(height * shares.letterInset)).withWidth(juce::roundToInt(height * shares.letterWidth));
}

juce::Rectangle<int> HotCuePads::timeArea(int pad) const
{
    auto area = padArea(pad);
    const auto height = (float)area.getHeight();
    if (stacked(area))
        return area.withTrimmedTop(juce::roundToInt(height * stackedLetterShare));
    return area.withLeft(letterArea(pad).getRight()).withTrimmedRight(juce::roundToInt(height * sideBySide(area).timeInset));
}

juce::FontOptions HotCuePads::timeFont(int pad) const
{
    const auto area = padArea(pad);
    return juce::FontOptions((float)area.getHeight() * (stacked(area) ? timeShare : sideBySide(area).time));
}

juce::String HotCuePads::timeText(int pad) const
{
    return padText(pad).fromFirstOccurrenceOf(" ", false, false);
}

bool HotCuePads::timeFits(int pad) const
{
    return juce::GlyphArrangement::getStringWidth(juce::Font(timeFont(pad)), timeText(pad)) <= (float)timeArea(pad).getWidth();
}

void HotCuePads::paint(juce::Graphics& g)
{
    paintGround(g);
    if (!tiled())
        paintDelete(g);
    for (int pad = 0; pad < HotCues::pads; ++pad)
        paintPad(g, pad);
}

void HotCuePads::paintGround(juce::Graphics& g) const
{
    if (editKeys)
        editpage::paintTile(g, getLocalBounds(), *editKeys, juce::String::fromUTF8("\xe2\x96\xb6"),
                            juce::String::fromUTF8("HOTCUES \xc2\xb7 JUMP"));
}

keyface::Face HotCuePads::faceFor(int part, bool lit, juce::Colour colour) const
{
    keyface::Condition condition;
    condition.enabled = usable;
    condition.lit = lit;
    condition.down = part == held;
    condition.over = part == under;
    const auto state = keyface::stateOf(condition);
    auto face = keyface::faceOf(state, colour);
    if (state == keyface::State::lit)
        face.ink = cueflag::inkOn(colour); // a cue may be dark
    return face;
}

void HotCuePads::paintDelete(juce::Graphics& g) const
{
    const auto face = faceFor(deleteKey, deleteIsArmed, palette::rec);
    surface::paintKey(g, deleteArea().toFloat(), face);
    g.setColour(face.inkSeen());
    g.setFont(deleteFont());
    g.drawText("DELETE", deleteArea(), juce::Justification::centred, false);
}

void HotCuePads::paintPad(juce::Graphics& g, int pad) const
{
    const auto area = padArea(pad);
    const auto& shownPad = shown[(size_t)pad];
    const auto face = faceFor(pad, shownPad.set, shownPad.colour);
    surface::paintKey(g, area.toFloat(), face);

    const auto height = (float)area.getHeight();
    const auto narrow = stacked(area);
    g.setColour(face.inkSeen());
    g.setFont(juce::FontOptions(height * letterShare, juce::Font::bold));
    g.drawText(HotCues::letter(pad), letterArea(pad), narrow ? juce::Justification::centred : juce::Justification::centredLeft, false);
    if (!shownPad.set || !timeFits(pad))
        return;
    g.setFont(timeFont(pad));
    g.drawText(timeText(pad), timeArea(pad),
               narrow ? juce::Justification::centred : juce::Justification::centredRight, false);
}

void HotCuePads::setMirrored(bool shouldMirror)
{
    if (mirrored == shouldMirror)
        return;
    mirrored = shouldMirror;
    repaint();
}

juce::FontOptions HotCuePads::deleteFont() const
{
    const auto word = juce::String("DELETE");
    const juce::FontOptions label((float)getHeight() * deleteLabelShare, juce::Font::bold);
    const auto width = juce::GlyphArrangement::getStringWidth(juce::Font(label), word);
    const auto room = (float)deleteArea().getWidth() * deleteFill;
    return width <= room || width <= 0.0f ? label : label.withHeight(label.getHeight() * room / width);
}

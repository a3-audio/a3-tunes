// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "WaveformStrip.h"

#include "CueFlag.h"
#include "Palette.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <optional>

namespace
{
// Shares of the strip's own size.
constexpr float labelShare = 0.11f;     // of the width: the name column
// Without the name column: a lane's edge mark, of the width (the editor's stem's wider), and its alpha unlit.
constexpr float edgeShare = 0.0022f, litEdgeShare = 0.0045f, edgeAlpha = 0.6f;
constexpr float playheadShare = 0.5f;   // of the wave area's width: the view's centre, the playhead's place unless scrolled
constexpr float peakHeightShare = 0.92f;
constexpr float textHeightShare = 0.28f; // of a row

// The mockup's event look (2026-12-06).
constexpr float labelStripShare = 0.09f;    // of the strip's height: bar numbers and flags
constexpr float labelSpacingShare = 0.07f;  // of the wave area's width: the least between two bar numbers
constexpr float fillAlpha = 0.14f;          // a block's fill: the waveform reads through it; a path's part twice over
constexpr float outlineAlpha = 0.7f;
constexpr float chipBackingAlpha = 0.7f;      // the dark pill under a chip's text, over the block's own backing
constexpr float backingAlpha = 0.5f;        // the lane's own dark under a block: the chip reads over loud peaks
constexpr float highlightShare = 0.06f;     // the editor's stem hairline, of a block's height
constexpr float dimAlpha = 0.35f;           // an inactive event: fill and outline, and its chip text
constexpr float passedFactor = 0.45f;       // the part before the playhead, against the rest
constexpr float cornerShare = 0.2f;         // of a block's height
constexpr float outlineShare = 0.12f;       // the selection's outline, of a block's height
constexpr float goodBarShare = 0.1f;        // the thumbs-up's bar along a block's top edge, of its height
constexpr float chipPadShare = 0.3f;        // left of the chip, of a block's height
constexpr float flagHeightShare = 0.55f;    // a flag, of the label strip
constexpr float handleAlpha = 0.6f;         // the selected shot's edge grips (EventDrag.h), over its outline

juce::Rectangle<float> toJuce(const eventmarkers::Rect& r)
{
    return {r.x, r.y, r.w, r.h};
}

float textWidth(const juce::FontOptions& font, const juce::String& text)
{
    juce::GlyphArrangement arrangement;
    arrangement.addLineOfText(juce::Font(font), text, 0.0f, 0.0f);
    return arrangement.getBoundingBox(0, -1, true).getWidth();
}

// What a chip draws and how wide: the glyph bold in the stem's colour, then the name and the length. What does not
// fit before `right` is dropped (the name and length first, then the glyph), never cut or run over the block's end.
struct ChipLayout
{
    ChipFit fit = ChipFit::none;
    juce::String glyph, rest;
    juce::FontOptions bold{1.0f}, plain{1.0f};
    float padding = 0.0f, glyphWidth = 0.0f, restWidth = 0.0f;

    // How far the drawn text reaches from the block's left edge, padding included; 0 when nothing is drawn.
    float reach() const
    {
        switch (fit)
        {
        case ChipFit::full: return padding + glyphWidth + restWidth;
        case ChipFit::glyphOnly: return padding + glyphWidth;
        case ChipFit::none: break;
        }
        return 0.0f;
    }
};

ChipLayout layoutChip(const StripMarker& m, double bars, const juce::Rectangle<float>& block, float right)
{
    ChipLayout layout;
    const auto text = juce::String::fromUTF8(eventmarkers::chipText(m.marker.kind, bars).c_str());
    const auto space = text.indexOfChar(' ');
    layout.glyph = text.substring(0, space);
    layout.rest = {}; // the icon alone: the event's name and length are too much to read on a strip
    const auto fontHeight = chipFontHeight(block.getHeight());
    layout.bold = juce::FontOptions(fontHeight, juce::Font::bold);
    layout.plain = juce::FontOptions(fontHeight);
    layout.padding = block.getHeight() * chipPadShare;
    layout.glyphWidth = textWidth(layout.bold, layout.glyph);
    layout.restWidth = textWidth(layout.plain, layout.rest);
    layout.fit = chipFit(layout.glyphWidth + layout.restWidth, layout.glyphWidth, right - block.getX(), layout.padding);
    return layout;
}

void paintChip(juce::Graphics& g, const StripMarker& m, const ChipLayout& layout, const juce::Rectangle<float>& block,
               float right, float alpha)
{
    if (layout.fit == ChipFit::none)
        return;
    const auto x = block.getX() + layout.padding;
    const auto area = [&](float left, float to) { return juce::Rectangle<float>(left, block.getY(), to - left, block.getHeight()); };
    const auto stem = palette::stem(m.marker.stem);
    // A dark pill of its own under the text: the shot row lies in the lane's middle, over the densest peaks.
    const auto textReach = layout.reach() - layout.padding;
    g.setColour(palette::background.withAlpha(chipBackingAlpha * (m.marker.active ? 1.0f : dimAlpha)));
    g.fillRoundedRectangle(chipBackingRect(block, textReach, layout.padding), block.getHeight() * cornerShare);
    g.setFont(layout.bold);
    g.setColour((m.marker.active ? stem : stem.withAlpha(dimAlpha)).withMultipliedAlpha(alpha));
    g.drawText(layout.glyph, area(x, x + layout.glyphWidth + 1.0f), juce::Justification::centredLeft, false);
    if (layout.fit == ChipFit::glyphOnly)
        return;
    g.setFont(layout.plain);
    g.setColour((m.marker.active ? palette::text : palette::textDim).withMultipliedAlpha(alpha));
    g.drawText(layout.rest, area(x + layout.glyphWidth, right), juce::Justification::centredLeft, false);
}

// Under the playhead the label stays with it, left of it: the event's icon in the stem's colour and the bars still
// to come, on the chip's dark pill, ending at the playhead (the chip at the block's start has scrolled away by then).
void paintPinnedLabel(juce::Graphics& g, const StripMarker& m, const juce::Rectangle<float>& block, float playheadX,
                      int barsLeft)
{
    const auto text = juce::String::fromUTF8(eventmarkers::chipText(m.marker.kind, 1.0).c_str());
    const auto glyph = text.substring(0, text.indexOfChar(' '));
    const auto number = " " + juce::String(barsLeft);
    const auto fontHeight = chipFontHeight(block.getHeight());
    const juce::FontOptions bold(fontHeight, juce::Font::bold), plain(fontHeight);
    const auto padding = block.getHeight() * chipPadShare;
    const auto glyphWidth = textWidth(bold, glyph), numberWidth = textWidth(plain, number);
    const auto room = block.withRight(playheadX);
    const auto fit = chipFit(glyphWidth + numberWidth, glyphWidth, room.getWidth(), padding);
    if (fit == ChipFit::none)
        return;
    const auto reach = padding + glyphWidth + (fit == ChipFit::full ? numberWidth : 0.0f);
    const auto from = room.withLeft(playheadX - (reach + padding * 0.6f)).withRight(playheadX);
    const auto stem = palette::stem(m.marker.stem);
    g.setColour(palette::background.withAlpha(chipBackingAlpha));
    g.fillRoundedRectangle(chipBackingRect(from, reach - padding, padding), block.getHeight() * cornerShare);
    const auto x = from.getX() + padding;
    const auto area = [&](float left, float to) { return juce::Rectangle<float>(left, block.getY(), to - left, block.getHeight()); };
    g.setFont(bold);
    g.setColour(stem);
    g.drawText(glyph, area(x, x + glyphWidth + 1.0f), juce::Justification::centredLeft, false);
    if (fit == ChipFit::glyphOnly)
        return;
    g.setFont(plain);
    g.setColour(palette::text);
    g.drawText(number, area(x + glyphWidth, from.getRight()), juce::Justification::centredLeft, false);
}

// The deck lanes' look (2026-12-13): the icon sits in the block's lower third, exactly in its bottom-left corner;
// under the playhead it is taken along at first contact (so it stays at the playhead's left, where a following event cannot cover it) with bar.beat beside it.
constexpr float laneIconShare = 1.0f / 3.0f;  // the icon's rows, of the block's height
constexpr float laneFontShare = 0.8f;         // the icon's letters, of those rows
constexpr float laneIconPadShare = 0.12f;     // either side of the icon, of those rows

float laneRows(const juce::Rectangle<float>& block)
{
    return block.getHeight() * laneIconShare;
}

juce::FontOptions laneFont(const juce::Rectangle<float>& block, bool bold)
{
    return bold ? juce::FontOptions(laneRows(block) * laneFontShare, juce::Font::bold)
                : juce::FontOptions(laneRows(block) * laneFontShare);
}

juce::String laneGlyph(const StripMarker& m)
{
    const auto text = juce::String::fromUTF8(eventmarkers::chipText(m.marker.kind, 1.0).c_str());
    return text.substring(0, text.indexOfChar(' '));
}

juce::Rectangle<float> laneIconRect(const juce::Rectangle<float>& block, const StripMarker& m, float x)
{
    const auto rows = laneRows(block);
    const auto width = textWidth(laneFont(block, true), laneGlyph(m)) + 2.0f * rows * laneIconPadShare;
    return {x, block.getBottom() - rows, width, rows};
}

juce::Rectangle<float> laneCountdownRect(const juce::Rectangle<float>& block, const juce::Rectangle<float>& icon,
                                         const juce::String& text)
{
    const auto width = textWidth(laneFont(block, false), text) + laneRows(block) * laneIconPadShare;
    return {icon.getRight(), icon.getY(), width, icon.getHeight()};
}

void paintLaneIcon(juce::Graphics& g, const StripMarker& m, const juce::Rectangle<float>& block,
                   const juce::Rectangle<float>& icon, float alpha)
{
    const auto stem = palette::stem(m.marker.stem);
    g.setColour(palette::background.withAlpha(chipBackingAlpha * (m.marker.active ? 1.0f : dimAlpha) * alpha));
    g.fillRect(icon);
    g.setFont(laneFont(block, true));
    g.setColour((m.marker.active ? stem : stem.withAlpha(dimAlpha)).withMultipliedAlpha(alpha));
    g.drawText(laneGlyph(m), icon, juce::Justification::centred, false);
}

// Where the label (icon, then bar.beat) starts under the playhead: it ends at the playhead, to its left, so a following
// event cannot cover it; at first contact it stays in its block's corner until the playhead has room for it.
float laneLabelX(const juce::Rectangle<float>& block, const juce::Rectangle<float>& icon, float countdownWidth,
                 float playheadX)
{
    return std::max(block.getX(), playheadX - icon.getWidth() - countdownWidth);
}

void paintLanePinned(juce::Graphics& g, const StripMarker& m, const juce::Rectangle<float>& block, float playheadX,
                     const juce::String& countdown)
{
    const auto text0 = laneCountdownRect(block, laneIconRect(block, m, 0.0f), countdown);
    const auto icon = laneIconRect(block, m, laneLabelX(block, laneIconRect(block, m, 0.0f), text0.getWidth(), playheadX));
    paintLaneIcon(g, m, block, icon, 1.0f);
    const auto text = laneCountdownRect(block, icon, countdown);
    g.setColour(palette::background.withAlpha(chipBackingAlpha));
    g.fillRect(text);
    g.setFont(laneFont(block, false));
    g.setColour(palette::text);
    g.drawText(countdown, text, juce::Justification::centredLeft, false);
}

// A block's outline path: round at the top, square at the bottom corners.
juce::Path laneBlockPath(const juce::Rectangle<float>& block, float corner)
{
    juce::Path path;
    path.addRoundedRectangle(block.getX(), block.getY(), block.getWidth(), block.getHeight(), corner, corner, true, true,
                             false, false);
    return path;
}

struct BlockLook
{
    bool chip = false;     // the chip is drawn: the rule allows it, it has room, and no block on top covers it
    bool now = false;      // the label stays at the playhead (paintPinnedLabel); the chip at the block's start is not drawn
    int countdownBars = 0; // the bars still to come, for that label
    double bars = 0.0;
    float pathRight = 0.0f; // x where the path's brighter part ends; <= the block's left: none
    bool good = false;      // the event carries a thumbs-up: a bar in palette::good along the block's top edge
    bool lane = false;      // the deck lanes' look: square bottom corners, the icon in the corner
    juce::String countdown; // lane look, under the playhead: bar.beat still to come
};

// One block in the part of it that `g`'s clip lets through, its brightness times `alpha`.
void paintBlockBody(juce::Graphics& g, const StripMarker& m, const juce::Rectangle<float>& block, const BlockLook& look,
                    float alpha)
{
    const auto colour = palette::stem(m.marker.stem);
    const auto corner = block.getHeight() * cornerShare;
    const auto active = m.marker.active;

    const auto shape = look.lane ? laneBlockPath(block, corner) : juce::Path();
    const auto fill = [&](juce::Colour c) {
        g.setColour(c);
        if (look.lane)
            g.fillPath(shape);
        else
            g.fillRoundedRectangle(block, corner);
    };
    fill(palette::background.withAlpha(backingAlpha * (active ? 1.0f : dimAlpha) * alpha));
    fill(colour.withAlpha((active ? fillAlpha : fillAlpha * dimAlpha) * alpha));
    if (look.pathRight > block.getX())
    {
        g.setColour(colour.withAlpha(fillAlpha * alpha));
        g.fillRect(block.withRight(std::min(look.pathRight, block.getRight())));
    }
    g.setColour(colour.withAlpha((active ? outlineAlpha : dimAlpha) * alpha));
    if (look.lane)
        g.strokePath(laneBlockPath(block.reduced(0.5f), corner), juce::PathStrokeType(1.0f));
    else
        g.drawRoundedRectangle(block.reduced(0.5f), corner, 1.0f);

    if (look.good)
    {
        g.setColour(palette::good.withAlpha((active ? 1.0f : dimAlpha) * alpha));
        g.fillRect(block.withHeight(std::max(2.0f, block.getHeight() * goodBarShare)));
    }

    // The lane look gives every event its icon, a tick and a block narrower than the icon too.
    if (look.lane && look.chip && !look.now)
        return paintLaneIcon(g, m, block, laneIconRect(block, m, block.getX()), alpha);
    const auto isTick = block.getWidth() < block.getHeight();
    if (isTick)
        return;
    if (!look.chip || look.now)
        return;
    paintChip(g, m, layoutChip(m, look.bars, block, block.getRight()), block, block.getRight(), alpha);
}

// A block in its stem's colour, dim when inactive. The part before the playhead is dimmed, the rest
// is not. The selected one gets a white outline (and always its chip); one of the editor's stem
// (eventmarkers::highlighted) a hairline in the colour the sphere rings it with.
void paintBlock(juce::Graphics& g, const StripMarker& m, const juce::Rectangle<float>& block, const BlockLook& look,
                float playheadX, bool selected, bool highlighted)
{
    const auto split = juce::roundToInt(playheadX);
    constexpr int far = 1000000; // a clip is a rectangle: these reach beyond any strip
    const auto allPassed = block.getRight() <= playheadX, nonePassed = block.getX() >= playheadX;
    if (!nonePassed)
    {
        const juce::Graphics::ScopedSaveState state(g);
        if (!allPassed)
            g.reduceClipRegion(juce::Rectangle<int>(-far, -far, far + split, 2 * far));
        paintBlockBody(g, m, block, look, passedFactor);
    }
    if (!allPassed)
    {
        const juce::Graphics::ScopedSaveState state(g);
        if (!nonePassed)
            g.reduceClipRegion(juce::Rectangle<int>(split, -far, far, 2 * far));
        paintBlockBody(g, m, block, look, 1.0f);
    }

    if (look.now && look.lane && look.countdown.isNotEmpty())
    {
        const juce::Graphics::ScopedSaveState state(g);
        g.reduceClipRegion(block.getSmallestIntegerContainer());
        paintLanePinned(g, m, block, playheadX, look.countdown);
    }
    else if (look.now && !look.lane && look.countdownBars > 0)
    {
        const juce::Graphics::ScopedSaveState state(g);
        g.reduceClipRegion(block.getSmallestIntegerContainer());
        paintPinnedLabel(g, m, block, playheadX, look.countdownBars);
    }

    if (highlighted && !selected)
    {
        g.setColour(palette::selected);
        g.drawRect(block.expanded(1.0f), std::max(2.0f, block.getHeight() * highlightShare)); // two pixels at least: one would blur over two
    }
    if (!selected)
        return;
    g.setColour(juce::Colours::white);
    const auto outline = std::max(1.0f, block.getHeight() * outlineShare);
    g.drawRoundedRectangle(block.expanded(1.0f), block.getHeight() * cornerShare, outline);
}

size_t markersInView(const std::vector<StripMarker>& markers, const eventmarkers::Window& window)
{
    size_t inView = 0;
    for (const auto& m : markers)
        if (m.shown && eventmarkers::blockRect(m.marker, m.seconds, m.runEndSeconds, window))
            ++inView;
    return inView;
}
} // namespace

WaveformStrip::WaveformStrip()
{
    setOpaque(true);
}

void WaveformStrip::setTrack(std::shared_ptr<const LoadedTrack> newTrack)
{
    if (newTrack != track)
        view.recentre();
    track = std::move(newTrack);
    selected = -1;
    phrases = track != nullptr ? track->open.data.phrases : std::vector<a3t::Phrase>{};
    cues = track != nullptr ? track->open.data.cues : std::vector<a3t::Cue>{};
    loops = track != nullptr ? cueloops::shown(track->open.data.loops) : std::vector<ShownLoop>{};
    rebuildFlags();
    setEvents(track != nullptr ? track->events : std::vector<a3t::Event>{});
    rebuildRows();
}

void WaveformStrip::rebuildFlags()
{
    flags = stripFlags(phrases, cues);
}

void WaveformStrip::setCues(std::vector<a3t::Cue> newCues)
{
    cues = std::move(newCues);
    rebuildFlags();
    repaint();
}

std::vector<float> WaveformStrip::cueLinesShown() const
{
    std::vector<float> lines;
    const auto wave = waveArea();
    for (const auto& flag : flags)
    {
        if (flag.kind != StripFlag::Kind::cue)
            continue;
        const auto x = xForSeconds(flag.seconds);
        if (x >= (float)wave.getX() && x < (float)wave.getRight())
            lines.push_back(x);
    }
    return lines;
}

std::vector<juce::Rectangle<float>> WaveformStrip::cueFlagsShown() const
{
    std::vector<juce::Rectangle<float>> shown;
    const auto wave = waveArea().toFloat();
    for (const auto& placed : placedFlags(cueMarks()))
        if (!placed.box.isEmpty() && placed.box.getRight() > wave.getX() && placed.box.getX() < wave.getRight())
            shown.push_back(placed.box);
    return shown;
}

double WaveformStrip::trackSeconds() const
{
    if (track == nullptr || track->open.layout.sampleRate <= 0)
        return 0.0;
    return (double)track->open.layout.lengthFrames / track->open.layout.sampleRate;
}

void WaveformStrip::setEvents(std::vector<a3t::Event> newEvents)
{
    grab.reset(); // the window's events: a drag of the old ones has nothing left to show
    showEvents(std::move(newEvents));
}

void WaveformStrip::showEvents(std::vector<a3t::Event> newEvents)
{
    events = std::move(newEvents);
    static const a3t::A3tData noTrack;
    markers.build(events, track != nullptr ? track->open.data : noTrack, trackSeconds());
    const auto& list = markers.markers();
    drawOrder.clear();
    for (size_t i = 0; i < list.size(); ++i)
        if (list[i].shown)
            drawOrder.push_back((int)i);
    std::stable_sort(drawOrder.begin(), drawOrder.end(), [&list](int a, int b) {
        return list[(size_t)a].runEndSeconds - list[(size_t)a].seconds > list[(size_t)b].runEndSeconds - list[(size_t)b].seconds;
    });
    if (selected >= (int)events.size())
        selected = -1;
    repaint();
}

void WaveformStrip::setMode(StripMode mode)
{
    if (mode == stripMode)
        return;
    stripMode = mode;
    rebuildRows();
}

void WaveformStrip::rebuildRows()
{
    rows = track != nullptr ? rowsFor(stripMode, track->audioTracks()) : std::vector<int>{};
    rowNames.clear();
    for (auto audioTrack : rows)
        rowNames.push_back(rowName(audioTrack));
    repaint();
}

void WaveformStrip::setPlayheadSeconds(double seconds)
{
    if (!std::isfinite(seconds) || seconds == playhead)
        return;
    playhead = seconds;
    repaint();
}

void WaveformStrip::setSpanSeconds(double seconds)
{
    span = juce::jlimit(minStripSpanSeconds, maxStripSpanSeconds, seconds);
    repaint();
}

void WaveformStrip::zoomBy(float wheelDelta)
{
    setSpanSeconds(zoomedSpan(span, wheelDelta));
}

double WaveformStrip::viewCentreSeconds() const
{
    return view.anchor(playhead, trackSeconds());
}

juce::Range<double> WaveformStrip::shownSeconds() const
{
    const auto wave = waveArea().toFloat();
    return {secondsAtX(wave.getX()), secondsAtX(wave.getRight())};
}

void WaveformStrip::scrollBy(double seconds)
{
    view.scrollBy(seconds, playhead, trackSeconds());
    repaint();
}

void WaveformStrip::recentre()
{
    view.recentre();
    repaint();
}

float WaveformStrip::playheadX() const
{
    return xForSeconds(playhead);
}

void WaveformStrip::setSelectedStem(int stem)
{
    if (stem == highlightedStem)
        return;
    highlightedStem = stem;
    repaint();
}

void WaveformStrip::setSelectedEvent(int index)
{
    const auto count = (int)events.size();
    selected = index >= 0 && index < count ? index : -1;
    repaint();
}

juce::String WaveformStrip::rowLabel(int row) const
{
    return row >= 0 && row < rowCount() ? rowNames[(size_t)row] : juce::String();
}

juce::Rectangle<int> WaveformStrip::waveArea() const
{
    auto area = getLocalBounds();
    area.removeFromLeft(withNames ? juce::roundToInt((float)getWidth() * labelShare) : 0);
    return area;
}

juce::Rectangle<int> WaveformStrip::rowArea(int row) const
{
    const auto count = rowCount();
    if (row < 0 || row >= count)
        return {};
    const auto top0 = labelHeight();
    const auto inner = getHeight() - top0;
    const auto top = top0 + inner * row / count;
    const auto bottom = top0 + inner * (row + 1) / count;
    return {0, top, getWidth(), bottom - top};
}

int WaveformStrip::labelHeight() const
{
    if (stripMode != StripMode::stems || rowCount() == 0)
        return 0;
    return juce::roundToInt((float)getHeight() * labelStripShare);
}

juce::Rectangle<int> WaveformStrip::labelArea() const
{
    return {0, 0, labelHeight() > 0 ? getWidth() : 0, labelHeight()};
}

juce::Rectangle<float> WaveformStrip::blockBounds(int index) const
{
    const auto& list = markers.markers();
    if (index < 0 || (size_t)index >= list.size() || !list[(size_t)index].shown)
        return {};
    const auto& m = list[(size_t)index];
    const auto window = markerWindow();
    const auto rect = laneRect(m.marker, eventmarkers::blockRect(m.marker, m.seconds, m.runEndSeconds, window), window);
    if (!rect)
        return {};
    return toJuce(*rect).translated((float)waveArea().getX(), (float)labelHeight());
}

// The block runs under the playhead: its label (icon and counter) stays left of the playhead until it is through.
bool WaveformStrip::runsUnderPlayhead(int index) const
{
    const auto& list = markers.markers();
    if (index < 0 || (size_t)index >= list.size())
        return false;
    const auto& m = list[(size_t)index];
    return m.shown && m.marker.active && m.runEndSeconds > m.seconds && m.seconds <= playhead && playhead < m.runEndSeconds
           && !blockBounds(index).isEmpty();
}

// The chips and tags the blocks in view may draw, by marker index: the count rule (or the selection) lets a block
// speak, it needs room, and eventmarkers::visibleChips silences those another block of their row lies over.
std::vector<eventmarkers::ChipVisibility> WaveformStrip::chipVisibility() const
{
    const auto& list = markers.markers();
    const auto window = markerWindow();
    const auto lettersFit = chipsShown();
    std::vector<int> order;
    for (const auto i : drawOrder)
        if (i != selected)
            order.push_back(i);
    if (selected >= 0 && (size_t)selected < list.size() && list[(size_t)selected].shown)
        order.push_back(selected);

    std::vector<eventmarkers::ChipSlot> slots;
    std::vector<int> slotMarker; // a block wholly outside the window has no slot: it covers nothing
    for (const auto i : order)
    {
        const auto& m = list[(size_t)i];
        const auto rect = laneRect(m.marker, eventmarkers::blockRect(m.marker, m.seconds, m.runEndSeconds, window), window);
        if (!rect)
            continue;
        const auto block = toJuce(*rect);
        eventmarkers::ChipSlot slot;
        slot.block = *rect;
        if (deckLanes)
        {
            // Every event has its icon, however short; the icon reaches beyond a block narrower than itself.
            if (lettersFit || i == selected)
                slot.chipWidth = laneIconRect(block, m, block.getX()).getWidth();
        }
        else if ((lettersFit || i == selected) && block.getWidth() >= block.getHeight())
            slot.chipWidth = std::min(layoutChip(m, runBars(track->open.data, m), block, block.getRight()).reach(), block.getWidth());
        slots.push_back(slot);
        slotMarker.push_back(i);
    }
    const auto shown = eventmarkers::visibleChips(slots, playheadX() - (float)waveArea().getX());
    std::vector<eventmarkers::ChipVisibility> byMarker(list.size());
    for (size_t k = 0; k < slotMarker.size(); ++k)
        byMarker[(size_t)slotMarker[k]] = shown[k];
    return byMarker;
}

// The one on top of its row speaks: a block drawn later over the same row under the playhead covers the label.
bool WaveformStrip::carriesLabel(int index) const
{
    if (!runsUnderPlayhead(index))
        return false;
    const auto mine = blockBounds(index);
    bool later = false;
    for (const auto i : drawOrder)
    {
        if (i == index)
            later = true;
        else if (later && runsUnderPlayhead(i) && std::abs(blockBounds(i).getY() - mine.getY()) < 0.5f)
            return false;
    }
    return true;
}

juce::Rectangle<float> WaveformStrip::laneChipBounds(int index) const
{
    const auto block = blockBounds(index);
    if (!deckLanes || track == nullptr || block.isEmpty())
        return {};
    const auto& m = markers.markers()[(size_t)index];
    const auto home = laneIconRect(block, m, block.getX());
    if (!carriesLabel(index))
        return home;
    const auto width = laneCountdownRect(block, home, countdownTextShown(index)).getWidth();
    return laneIconRect(block, m, laneLabelX(block, home, width, playheadX()));
}

juce::String WaveformStrip::countdownTextShown(int index) const
{
    if (!deckLanes || track == nullptr || !carriesLabel(index))
        return {};
    return countdownText(track->open.data, markers.markers()[(size_t)index], playhead);
}

juce::Rectangle<float> WaveformStrip::countdownBounds(int index) const
{
    const auto text = countdownTextShown(index);
    if (text.isEmpty())
        return {};
    return laneCountdownRect(blockBounds(index), laneChipBounds(index), text);
}

int WaveformStrip::countdownShown(int index) const
{
    if (!carriesLabel(index))
        return 0;
    return barsLeft(track->open.data, markers.markers()[(size_t)index], playhead);
}

bool WaveformStrip::chipShown(int index) const
{
    const auto shown = chipVisibility();
    return index >= 0 && (size_t)index < shown.size() && shown[(size_t)index].chip;
}

// The limit counts the blocks in view, not the track's whole list.
bool WaveformStrip::chipsShown() const
{
    return markersInView(markers.markers(), markerWindow()) <= eventmarkers::maxLetteredMarkers;
}

std::vector<BarLabel> WaveformStrip::barLabelsShown() const
{
    if (track == nullptr || waveArea().getWidth() <= 0)
        return {};
    const auto g = grid();
    const auto start = (double)g.originColumn * g.secondsPerColumn;
    const auto width = (double)waveArea().getWidth();
    return barLabels(track->open.data, start, start + width * g.secondsPerColumn,
                     width * labelSpacingShare * g.secondsPerColumn);
}

waveformColumns::Grid WaveformStrip::grid() const
{
    const auto width = waveArea().getWidth();
    return waveformColumns::gridFor(viewCentreSeconds(), span, width, (double)width * playheadShare);
}

eventmarkers::Window WaveformStrip::markerWindow() const
{
    const auto g = grid();
    const auto rowsShown = std::max(1, rowCount());
    return {(double)g.originColumn * g.secondsPerColumn, g.secondsPerColumn, (float)waveArea().getWidth(),
            (float)(getHeight() - labelHeight()) * (float)eventmarkers::laneCount / (float)rowsShown};
}

float WaveformStrip::xForSeconds(double seconds) const
{
    return (float)waveArea().getX() + (float)waveformColumns::timeToX(seconds, grid());
}

double WaveformStrip::secondsAtX(float x) const
{
    const auto g = grid();
    return ((double)(x - (float)waveArea().getX()) + (double)g.originColumn) * g.secondsPerColumn;
}

juce::Rectangle<int> WaveformStrip::noticeArea(int row) const
{
    const auto area = rowArea(row).getIntersection(waveArea());
    return area.withTrimmedLeft(juce::roundToInt((float)area.getWidth() * (playheadShare + 0.05f)));
}

juce::String WaveformStrip::notice() const
{
    if (track == nullptr)
        return "no track";
    if (!track->waveform)
        return "no waveform";
    return {};
}

juce::Colour WaveformStrip::rowColour(int row) const
{
    return rows[(size_t)row] == 0 ? palette::original : palette::stem(rows[(size_t)row] - 1);
}

void WaveformStrip::paint(juce::Graphics& g)
{
    g.fillAll(palette::background);
    g.setColour(palette::panel);
    g.fillRect(getLocalBounds().withRight(waveArea().getX()));

    for (int row = 0; row < rowCount(); ++row)
    {
        paintPeaks(g, row);
        g.setColour(palette::outline);
        g.drawHorizontalLine(rowArea(row).getBottom() - 1, 0.0f, (float)getWidth());
    }
    paintLoops(g);
    paintCueLines(g);
    // Over every row at once: a pos or width marker reaches into the neighbouring lane.
    if (stripMode == StripMode::stems)
        paintMarkers(g);
    paintHandles(g);
    paintLabels(g);
    paintLabelStrip(g);

    const auto x = playheadX();
    if (x < (float)waveArea().getX() || x > (float)waveArea().getRight())
        return;
    g.setColour(palette::playhead);
    g.drawLine(x, 0.0f, x, (float)getHeight(), std::max(1.0f, (float)getWidth() * 0.0015f));
}

// A cue's time, as a thin line through every lane in the cue's colour, over the waves and under the blocks.
void WaveformStrip::paintCueLines(juce::Graphics& g) const
{
    if (rowCount() == 0)
        return;
    const auto top = (float)rowArea(0).getY();
    const auto bottom = (float)rowArea(rowCount() - 1).getBottom();
    const auto width = std::max(1.0f, (float)getWidth() * 0.0015f);
    for (const auto& flag : flags)
    {
        if (flag.kind != StripFlag::Kind::cue)
            continue;
        const auto x = xForSeconds(flag.seconds);
        if (x < (float)waveArea().getX() || x >= (float)waveArea().getRight())
            continue;
        g.setColour(flag.colour.value_or(palette::selected).withAlpha(cueflag::lineAlpha));
        g.fillRect(x - width * 0.5f, top, width, bottom - top);
    }
}

void WaveformStrip::setNameColumn(bool on)
{
    if (withNames == on)
        return;
    withNames = on;
    resized();
    repaint();
}

juce::Rectangle<int> WaveformStrip::laneEdge(int row) const
{
    if (withNames || stripMode != StripMode::stems || row < 0 || row >= rowCount())
        return {};
    const auto lit = rows[(size_t)row] - 1 == highlightedStem;
    const auto width = std::max(2, juce::roundToInt((float)getWidth() * (lit ? litEdgeShare : edgeShare)));
    return rowArea(row).withWidth(width).withTrimmedBottom(1);
}

void WaveformStrip::paintLabels(juce::Graphics& g) const
{
    if (!withNames)
    {
        for (int row = 0; row < rowCount(); ++row)
        {
            const auto lit = rows[(size_t)row] - 1 == highlightedStem;
            g.setColour(rowColour(row).withAlpha(lit ? 1.0f : edgeAlpha));
            g.fillRect(laneEdge(row));
        }
        return;
    }
    for (int row = 0; row < rowCount(); ++row)
    {
        const auto area = rowArea(row).withRight(waveArea().getX());
        // The editor's stem: its name lit, as the lit tab key (its lane chooses it).
        if (stripMode == StripMode::stems && rows[(size_t)row] - 1 == highlightedStem)
        {
            g.setColour(palette::outline);
            g.fillRect(area.withTrimmedBottom(1));
        }
        g.setColour(rowColour(row));
        g.setFont(juce::FontOptions(std::min((float)area.getHeight() * textHeightShare, (float)area.getWidth() * 0.16f)));
        g.drawFittedText(rowNames[(size_t)row], area.reduced(area.getWidth() / 12, 0), juce::Justification::centredLeft, 1);
    }
}

void WaveformStrip::paintPeaks(juce::Graphics& g, int row) const
{
    const auto area = rowArea(row).getIntersection(waveArea());
    if (!track->waveform)
    {
        // Beside the playhead, not under it.
        g.setColour(palette::textDim);
        g.setFont(juce::FontOptions((float)area.getHeight() * textHeightShare));
        g.drawText("no waveform", noticeArea(row), juce::Justification::centred, false);
        return;
    }

    const auto& waveform = *track->waveform;
    const auto g0 = grid();
    const auto cps = (double)waveform.columnsPerSecond;
    const auto centre = (float)area.getCentreY();
    const auto scale = (float)area.getHeight() * 0.5f * peakHeightShare / 127.0f;
    g.setColour(rowColour(row));
    for (int x = 0; x < area.getWidth(); ++x)
    {
        const auto k = g0.originColumn + x;
        const auto first = (long long)std::floor(waveformColumns::columnStart(k, g0) * cps);
        const auto end = std::max(first + 1, (long long)std::ceil(waveformColumns::columnEnd(k, g0) * cps));
        const auto [low, high] = peakRange(waveform, rows[(size_t)row], first, end);
        g.fillRect(peakColumnRect((float)(area.getX() + x), centre, scale, low, high));
    }
}

// Each event's block, the longest first so a shorter one lies over it (and is the one a click hits),
// the selected one last.
void WaveformStrip::paintMarkers(juce::Graphics& g) const
{
    const juce::Graphics::ScopedSaveState state(g);
    g.reduceClipRegion(waveArea());
    g.setOrigin(waveArea().getTopLeft().translated(0, labelHeight()));
    const auto window = markerWindow();
    const auto& list = markers.markers();

    const auto visibility = chipVisibility();
    const auto playheadX = this->playheadX() - (float)waveArea().getX();
    const auto paintOne = [&](int i, bool isSelected) {
        const auto& m = list[(size_t)i];
        const auto rect = laneRect(m.marker, eventmarkers::blockRect(m.marker, m.seconds, m.runEndSeconds, window), window);
        if (!rect)
            return;
        BlockLook look;
        look.chip = visibility[(size_t)i].chip;
        look.bars = runBars(track->open.data, m);
        look.now = carriesLabel(i);
        look.countdownBars = look.now ? barsLeft(track->open.data, m, playhead) : 0;
        look.lane = deckLanes;
        look.good = markedGood(i);
        if (look.now)
            look.countdown = countdownText(track->open.data, m, playhead);
        if (m.pathEndSeconds > m.seconds && m.pathEndSeconds < m.runEndSeconds)
            look.pathRight = eventmarkers::xOf(window, m.pathEndSeconds);
        paintBlock(g, m, toJuce(*rect), look, playheadX, isSelected,
                   eventmarkers::highlighted(m.marker, highlightedStem));
    };
    for (const auto i : drawOrder)
        if (i != selected)
            paintOne(i, false);
    if (selected >= 0 && (size_t)selected < list.size() && list[(size_t)selected].shown)
        paintOne(selected, true);
}

// Bar numbers in the upper part of the strip, with a tick at each bar; phrase and cue flags below.
void WaveformStrip::paintLabelStrip(juce::Graphics& g) const
{
    const auto area = labelArea();
    if (area.isEmpty())
        return;
    g.setColour(palette::panel);
    g.fillRect(area);
    g.setColour(palette::outline);
    g.drawHorizontalLine(area.getBottom() - 1, 0.0f, (float)getWidth());

    const juce::Graphics::ScopedSaveState state(g);
    g.reduceClipRegion(waveArea().getIntersection(area));
    const auto height = (float)area.getHeight();
    g.setFont(juce::FontOptions(height * 0.42f));
    for (const auto& label : barLabelsShown())
    {
        const auto x = xForSeconds(label.seconds);
        g.setColour(palette::outline);
        g.drawVerticalLine(juce::roundToInt(x), height * 0.55f, height);
        g.setColour(palette::textDim);
        g.drawText(juce::String(label.bar), juce::Rectangle<float>(x + 2.0f, 0.0f, height * 3.0f, height * 0.5f),
                   juce::Justification::centredLeft, false);
    }

    const auto flagHeight = height * flagHeightShare;
    const auto flagFont = juce::FontOptions(flagHeight * 0.7f, juce::Font::bold);
    g.setFont(flagFont);
    for (const auto& flag : flags)
    {
        if (flag.kind == StripFlag::Kind::cue)
            continue; // the cue markers below, over the sections
        const auto x = xForSeconds(flag.seconds);
        const auto width = textWidth(flagFont, flag.text) + flagHeight * 0.8f;
        if (x + width < (float)waveArea().getX() || x > (float)getWidth())
            continue;
        const juce::Rectangle<float> chip(x, height - flagHeight - 1.0f, width, flagHeight);
        const auto fill = flag.colour.value_or(palette::section);
        g.setColour(fill);
        g.fillRoundedRectangle(chip, flagHeight * 0.25f);
        g.setColour(cueflag::inkOn(fill));
        g.drawText(flag.text, chip, juce::Justification::centred, false);
    }
    const auto marks = cueMarks();
    const auto placed = placedFlags(marks);
    for (size_t i = 0; i < marks.size(); ++i)
        cueflag::paintFlag(g, marks[i], placed[i]);
}

std::vector<cueflag::Mark> WaveformStrip::cueMarks() const
{
    std::vector<cueflag::Mark> marks;
    for (const auto& flag : flags)
        if (flag.kind == StripFlag::Kind::cue)
            marks.push_back(cueflag::markOf(flag, xForSeconds(flag.seconds)));
    return marks;
}

// The cue flags' band: the label strip's lower part, one row (the bar numbers keep the upper part).
std::vector<cueflag::Placed> WaveformStrip::placedFlags(const std::vector<cueflag::Mark>& marks) const
{
    const auto area = labelArea().toFloat();
    if (area.isEmpty())
        return std::vector<cueflag::Placed>(marks.size());
    const auto flagHeight = area.getHeight() * flagHeightShare;
    const juce::Rectangle<float> band(0.0f, area.getBottom() - flagHeight - 1.0f, (float)getWidth(), flagHeight);
    return cueflag::layout(marks, band, flagHeight);
}

void WaveformStrip::resized()
{
    repaint();
}

void WaveformStrip::clickAt(juce::Point<float> point)
{
    if (track == nullptr || !getLocalBounds().toFloat().contains(point))
        return;
    if (!waveArea().toFloat().contains(point))
    {
        chooseStemAt(point.y); // a lane's name
        return;
    }
    if (stripMode == StripMode::stems)
    {
        const auto hit = deckLanes ? blockUnder(point)
                                   : markerAt(markers.markers(), point.x - (float)waveArea().getX(),
                                              point.y - (float)labelHeight(), markerWindow());
        if (hit >= 0)
        {
            setSelectedEvent(hit);
            if (onSelectEvent)
                onSelectEvent(hit);
            return;
        }
        chooseStemAt(point.y);
    }
    const auto seconds = juce::jlimit(0.0, trackSeconds(), secondsAtX(point.x));
    view.recentre(); // the hand touched the playhead: the view centres on it again
    if (onSeek)
        onSeek(seconds);
}

// With the events filling their lanes, a click hits the block where it is drawn: the topmost (drawn last) first.
int WaveformStrip::blockUnder(juce::Point<float> point) const
{
    for (auto it = drawOrder.rbegin(); it != drawOrder.rend(); ++it)
        if (blockBounds(*it).contains(point))
            return *it;
    return -1;
}

void WaveformStrip::chooseStemAt(float y)
{
    if (stripMode != StripMode::stems || !onSelectStem)
        return;
    for (int row = 0; row < rowCount(); ++row)
        if (rows[(size_t)row] > 0 && (float)rowArea(row).getY() <= y && y < (float)rowArea(row).getBottom())
            onSelectStem(rows[(size_t)row] - 1);
}

namespace
{
// One hand's pointer: X gives a touch and its emulated mouse the same index, so the kind tells them apart.
int pointerOf(const juce::MouseInputSource& source)
{
    return (int)source.getType() * 1000 + source.getIndex();
}
} // namespace

void WaveformStrip::mouseDown(const juce::MouseEvent& event)
{
    pressAt(event.position, event.mods, pointerOf(event.source));
}

void WaveformStrip::mouseDrag(const juce::MouseEvent& event)
{
    dragTo(event.position, event.mods, pointerOf(event.source));
}

void WaveformStrip::mouseUp(const juce::MouseEvent& event)
{
    releaseAt(event.position, event.mods, pointerOf(event.source));
}

void WaveformStrip::mouseMove(const juce::MouseEvent& event)
{
    setMouseCursor(eventdrag::cursorFor(zoneAt(event.position)));
}

// The block a press at `point` lands on, as clickAt finds it; -1: none.
int WaveformStrip::hitAt(juce::Point<float> point) const
{
    return deckLanes ? blockUnder(point)
                     : markerAt(markers.markers(), point.x - (float)waveArea().getX(), point.y - (float)labelHeight(),
                                markerWindow());
}

bool WaveformStrip::resizable(int index) const
{
    return index >= 0 && (size_t)index < events.size() && events[(size_t)index].type == a3t::EventType::shot;
}

eventdrag::Zone WaveformStrip::zoneAt(juce::Point<float> point) const
{
    if (!canDragEvent || track == nullptr || stripMode != StripMode::stems || !waveArea().toFloat().contains(point))
        return eventdrag::Zone::none;
    const auto hit = hitAt(point);
    if (hit < 0 || !canDragEvent(hit))
        return eventdrag::Zone::none;
    return eventdrag::zoneAt(blockBounds(hit), point, resizable(hit));
}

std::optional<double> WaveformStrip::beatAtX(float x) const
{
    if (track == nullptr)
        return std::nullopt;
    return secondsToBeat(track->open.data, secondsAtX(x));
}

eventdrag::Limits WaveformStrip::dragLimits() const
{
    eventdrag::Limits limits;
    const auto& data = track->open.data;
    limits.beatsPerBar = data.analysis.grid ? std::max(1, data.analysis.grid->beatsPerBar) : 4;
    limits.lastBeat = secondsToBeat(data, trackSeconds()).value_or(0.0);
    return limits;
}

// The span the grabbed block takes with the pointer at `point`.
eventdrag::Span WaveformStrip::draggedTo(juce::Point<float> point, juce::ModifierKeys mods) const
{
    const auto beat = beatAtX(point.x);
    if (!beat)
        return grab->now;
    return eventdrag::dragged(grab->from, resizable(grab->index), grab->zone, *beat - grab->anchorBeat, mods.isAltDown(),
                              dragLimits());
}

void WaveformStrip::pressAt(juce::Point<float> point, juce::ModifierKeys, int pointer)
{
    const auto zone = zoneAt(point);
    const auto hit = zone != eventdrag::Zone::none ? hitAt(point) : -1;
    const auto pressed = hit >= 0 ? std::optional<a3t::Event>(events[(size_t)hit]) : std::nullopt;
    const auto anchor = beatAtX(point.x);
    clickAt(point);
    // The click may have changed the events (SHIFT and a tap deletes): only the block as it was pressed is grabbed.
    if (grab || !pressed || !anchor || (size_t)hit >= events.size() || !(events[(size_t)hit] == *pressed))
        return;
    Grab next;
    next.index = hit;
    next.zone = zone;
    next.pointer = pointer;
    next.anchorBeat = *anchor;
    next.from = next.now = {pressed->beat, pressed->bars};
    next.before = events;
    grab = std::move(next);
}

void WaveformStrip::previewGrab()
{
    auto shown = grab->before;
    shown[(size_t)grab->index].beat = grab->now.beat;
    shown[(size_t)grab->index].bars = grab->now.bars;
    showEvents(std::move(shown));
}

void WaveformStrip::dragTo(juce::Point<float> point, juce::ModifierKeys mods, int pointer)
{
    if (!grab || grab->pointer != pointer)
        return;
    const auto now = draggedTo(point, mods);
    if (now == grab->now)
        return;
    grab->now = now;
    previewGrab();
}

void WaveformStrip::releaseAt(juce::Point<float> point, juce::ModifierKeys mods, int pointer)
{
    if (!grab || grab->pointer != pointer)
        return;
    const auto done = *grab;
    const auto now = draggedTo(point, mods);
    cancelDrag();
    if (now != done.from && onEventDragged)
        onEventDragged(done.index, done.zone, now);
}

bool WaveformStrip::cancelDrag()
{
    if (!grab)
        return false;
    auto before = std::move(grab->before);
    grab.reset();
    showEvents(std::move(before));
    return true;
}

juce::Rectangle<float> WaveformStrip::handleArea(int index, eventdrag::Zone edge) const
{
    const auto shownSelected = grab ? grab->index : selected;
    if (!canDragEvent || index != shownSelected || !canDragEvent(index))
        return {};
    return eventdrag::edgeArea(blockBounds(index), edge, resizable(index));
}

// The selected shot's grips: its two edges in its stem's colour, over its outline, so the hand finds them.
void WaveformStrip::paintHandles(juce::Graphics& g) const
{
    const auto index = grab ? grab->index : selected;
    if (stripMode != StripMode::stems || index < 0 || (size_t)index >= events.size())
        return;
    const juce::Graphics::ScopedSaveState state(g);
    g.reduceClipRegion(waveArea());
    g.setColour(palette::stem(events[(size_t)index].stem).withAlpha(handleAlpha));
    for (const auto edge : {eventdrag::Zone::start, eventdrag::Zone::end})
        g.fillRect(handleArea(index, edge));
}

void WaveformStrip::mouseWheelMove(const juce::MouseEvent& event, const juce::MouseWheelDetails& wheel)
{
    if (const auto seconds = wheelScrollSeconds(wheel, event.mods, span))
        scrollBy(*seconds);
    else if (event.mods.isCtrlDown())
        zoomBy(wheel.deltaY * 4.0f);
}

void WaveformStrip::setDeckLanes(bool on)
{
    if (deckLanes == on)
        return;
    deckLanes = on;
    repaint();
}

std::optional<eventmarkers::Rect> WaveformStrip::laneRect(const eventmarkers::Marker& marker,
                                                           std::optional<eventmarkers::Rect> rect,
                                                           const eventmarkers::Window& window) const
{
    if (!rect || !deckLanes)
        return rect;
    const auto lane = window.height / (float)eventmarkers::laneCount;
    rect->y = lane * (float)std::clamp(marker.stem, 0, eventmarkers::laneCount - 1);
    rect->h = lane;
    return rect;
}

void WaveformStrip::setLoops(std::vector<ShownLoop> newLoops)
{
    loops = std::move(newLoops);
    repaint();
}

std::vector<juce::Rectangle<float>> WaveformStrip::loopAreas() const
{
    std::vector<juce::Rectangle<float>> areas;
    if (!deckLanes || track == nullptr || rowCount() == 0)
        return areas;
    const auto top = (float)rowArea(0).getY();
    const auto bottom = (float)rowArea(rowCount() - 1).getBottom();
    const auto wave = waveArea().toFloat();
    for (const auto& loop : loops)
    {
        const auto left = std::max(wave.getX(), xForSeconds(loop.in));
        const auto right = std::min(wave.getRight(), xForSeconds(loop.out));
        if (right > left)
            areas.push_back({left, top, right - left, bottom - top});
    }
    return areas;
}

// Each loop as LoopBand draws it; an edge cut by the view's border is not drawn.
void WaveformStrip::paintLoops(juce::Graphics& g) const
{
    if (!deckLanes || track == nullptr || rowCount() == 0)
        return;
    const auto wave = waveArea().toFloat();
    const auto top = (float)rowArea(0).getY();
    const auto bottom = (float)rowArea(rowCount() - 1).getBottom();
    for (const auto& loop : loops)
    {
        const auto from = xForSeconds(loop.in), to = xForSeconds(loop.out);
        const auto left = std::max(wave.getX(), from), right = std::min(wave.getRight(), to);
        if (right > left)
            loopband::paint(g, {left, top, right - left, bottom - top}, loop, from >= wave.getX(), to <= wave.getRight());
    }
}

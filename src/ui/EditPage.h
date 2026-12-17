// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
// The EDIT page under the header (mockup tunes-edit-workflow, approved 2026-12-17), top to bottom: the toolbar across
// the full width (the selected event's title, MOVE, UNDO REDO); at the left the polar view with its Top | Side | 3D tilt
// bar under it, at the right the selected deck's stem lanes with each stem's G, W over M, S at their left; the workflow
// row, eight tiles left to right in the order the work goes (1 EVENT, 2 START POSITION, 3 LENGTH, 4 MOTION, 5 SPEED,
// 6 HEIGHT, 7 NEXT, then HOTCUES with LISTEN EVENT under the pads); the deck select bar (A, B) last. Every bar and tile is
// one box in the panel's colour; a tile carries its number and name at its top. Keys are a share of the page's width
// (70 at 1920), the rest are shares of the font line, the tiles' widths shares of the row (the mockup's).
// Pure, as DualView: no window, no pixel literals. Also the bars' look (paintBox, paintTile, paintCaption, paintSeparator).
#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

#include <array>

namespace editpage
{
constexpr int decks = 2;

// In font lines: the gap between bars (the PLAY page's), a key's height (PLAY's), the gap between keys, the
// padding inside a box at the ends, and a vertical caption's column.
constexpr float gapLines = 0.3f, keyLines = 1.46f, keyGapLines = 0.23f, paddingLines = 0.38f, captionLines = 0.62f;
// Of the page's width: one key (the mockup's 70 at 1920); the polar column at most.
constexpr float keyWidthShare = 70.0f / 1920.0f, polarColumnShare = 0.29f;
// Of the lanes' width: the stems' controls at their left.
constexpr float laneControlsShare = 0.06f;
// The workflow row's tiles, left to right.
enum class Tile
{
    event,
    start,
    length,
    motion,
    speed,
    height,
    next,
    hotcue
};
constexpr int tiles = 8;
// A tile's body holds this many key rows (and their gaps); its head and its foot line are shares of the font line.
constexpr int tileKeyRows = 5;
constexpr float tileHeadLines = 1.0f, tileFootLines = 0.7f;
// The HOTCUE tile: its pads in columns and rows over the LISTEN EVENT key, which is this many keys high.
constexpr int hotcueColumns = 2, hotcueRows = 4;
constexpr float listenKeys = 1.5f;

// The one key size and spacing every bar uses.
struct Keys
{
    int width = 0, height = 0, gap = 0, padding = 0, caption = 0;
    int head = 0, foot = 0; // a tile's head (its number and name) and its foot line
};

struct Layout
{
    int gap = 0;       // between bars and at the page's edges
    int barHeight = 0; // a key and a key gap above and below it
    Keys keys;
    juce::Rectangle<int> toolbar;      // the selected event's title, MOVE, UNDO REDO
    juce::Rectangle<int> sphere;       // square, centred over the view bar
    juce::Rectangle<int> viewBar;      // Top | Side | 3D tilt
    juce::Rectangle<int> laneControls; // the stems' G, W over M, S
    juce::Rectangle<int> strip;        // the ruler over the stem lanes
    std::array<juce::Rectangle<int>, tiles> workflow; // the tiles, left to right
    juce::Rectangle<int> hotcuePads, listen;          // inside the HOTCUE tile: the pads, LISTEN EVENT under them
    juce::Rectangle<int> deckBar[decks];

    juce::Rectangle<int> tile(Tile t) const { return workflow[(size_t)t]; }
};

// `page`: what the window leaves under its header, less the status line; `lineHeight`: the font's line.
Layout layoutFor(juce::Rectangle<int> page, int lineHeight);

// A bar's box: the panel's colour, the outline's edge, round corners a share of the key gap.
void paintBox(juce::Graphics&, juce::Rectangle<int> box, const Keys&, juce::Colour edge);
// A workflow tile's box and its head: the number (or a sign) in a round badge, then the tile's name.
void paintTile(juce::Graphics&, juce::Rectangle<int> box, const Keys&, const juce::String& badge, const juce::String& name);
// What a tile leaves its controls: inside the padding, under the head.
juce::Rectangle<int> tileBody(juce::Rectangle<int> box, const Keys&);
// A tile's foot line: the bottom of its body, a hint or a readout in the dim text.
juce::Rectangle<int> tileFoot(juce::Rectangle<int> box, const Keys&);
void paintFoot(juce::Graphics&, juce::Rectangle<int> box, const Keys&, const juce::String& text);
// A section's caption written upwards in its column (the mockup's ADD, MOVE, SHAPE, HOTCUE).
void paintCaption(juce::Graphics&, juce::Rectangle<int> column, const juce::String& text, const Keys&);
// A thin line between sections, as high as a key, centred in `slot`.
void paintSeparator(juce::Graphics&, juce::Rectangle<int> slot, const Keys&);
// A key's font in this style: a share of its height, shrunk so `widest` fits its width.
juce::FontOptions keyFont(const Keys&, const juce::String& widest, int keyWidth);

// The bars' keys: LookAndFeel_V4's, their letters at `letterHeight` (keyFont's), so every word fits its key
// on one line. A component that holds keys owns one and sets it on them (and back to null before they go).
class KeyLook : public juce::LookAndFeel_V4
{
public:
    float letterHeight = 0.0f; // 0: V4's own
    juce::Font getTextButtonFont(juce::TextButton&, int buttonHeight) override;
};
} // namespace editpage

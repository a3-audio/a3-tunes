// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
// The EDIT page under the header (mockup tunes-edit-workflow, approved 2026-12-17; reworked after the feedback of
// 2026-12-18), top to bottom: the deck select bar (A, B); the selected deck's stem lanes across the full width, each
// stem's G, W over M, S at their left; the three viewers TOP, SIDE and 3D side by side, as large as each other, with the
// HOTCUES tile (LISTEN EVENT under its pads) at their right; the workflow row (no move bar over it: its title, MOVE,
// UNDO REDO are tile 1's since 2026-12-18), its tiles left to right in the order the work goes (1 EVENT, 2 START
// POSITION over 3 LENGTH, 4 AZIMUTH with SPEED's pot, 6 ELEVATION, 7 WIDTH, 8 NEXT). Every bar and tile is one box in the panel's
// colour; a tile carries its number and name at its top. Keys are a share of the page's width (70 at 1920), the rest
// are shares of the font line, the tiles' widths shares of the row (the mockup's), the lanes' and the viewers' heights
// shares of what the bars leave them.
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
// Of the page's width: one key (the mockup's 70 at 1920). Of the viewers' row: the HOTCUES tile (the mockup's 246 of
// its 1884 wide row).
constexpr float keyWidthShare = 70.0f / 1920.0f, hotcueShare = 246.0f / 1884.0f;
// The deck bar's < and > keys (previous and next track): as high as a key, this share of a key's width each.
constexpr float navKeyShare = 0.5f;
// Of the lanes' width: the stems' controls at their left.
constexpr float laneControlsShare = 0.06f;
// The workflow row's tiles, left to right; 2 START POSITION stands over 3 LENGTH in one column, half high each, and
// 5 SPEED is gone, its pot in 4 AZIMUTH (feedback 2026-12-18; the badges keep their numbers). 7 WIDTH stands between
// 6 ELEVATION and 8 NEXT (2026-12-18).
enum class Tile
{
    event,
    start,
    length,
    motion,
    height,
    width,
    next
};
constexpr int tiles = 7;
// The three viewers under the lanes, left to right.
enum class Viewer
{
    top,
    side,
    tilt
};
constexpr int viewerCount = 3;
// Of the height between the deck select bar and the workflow row: the lanes'; the viewers take the rest.
constexpr float lanesShare = 0.4f;
// A tile's body holds this many key rows (and their gaps); its head and its foot line are shares of the font line.
constexpr int tileKeyRows = 5;
constexpr float tileHeadLines = 1.0f, tileFootLines = 0.7f;
// The HOTCUE tile: its pads in columns and rows over the LISTEN EVENT key, which is this many keys high.
constexpr int hotcueColumns = 2, hotcueRows = 4;
constexpr float listenKeys = 1.5f;

// Small displays (2026-12-18): on a page lower than the one under the 1920x1080 window, the workflow row's keys give
// back height, so the stem lanes and the HOTCUES pads get it. Measured in font lines, so every font sees the same page:
// at referencePageLines and above a key is full (keyLines), under it its share of a full key falls by keysSlope for
// each share of the reference the page loses, down to keysFloor. A ramp, not a switch: 1600x900 and 1280x720 lie on it.
constexpr float referencePageLines = 38.0f, keysSlope = 2.0f, keysFloor = 0.45f;
// The share of a full key the tiles' keys have on a page `pageHeight` high at a font line of `lineHeight`.
float keyShareFor(int pageHeight, int lineHeight);
// A lower key keeps more of its letters: up to this many times its own share of a lower key (keyFont), never more
// than a full key's.
constexpr float lettersGainLimit = 1.6f;

// The one key size and spacing every bar uses.
struct Keys
{
    int width = 0, height = 0, gap = 0, padding = 0, caption = 0;
    int head = 0, foot = 0;    // a tile's head (its number and name) and its foot line
    float lettersGain = 1.0f; // a lowered key's letters, of its own share (keyFont); 1 at the full key
};

struct Layout
{
    int gap = 0;       // between bars and at the page's edges
    int barHeight = 0; // a full key and a key gap above and below it: the deck select bar keeps its keys whole
    Keys keys;
    juce::Rectangle<int> deckBar[decks];
    juce::Rectangle<int> prevKey[decks], nextKey[decks]; // inside each deck bar, at its right end: < and >
    juce::Rectangle<int> laneControls; // the stems' G, W over M, S
    juce::Rectangle<int> strip;        // the ruler over the stem lanes
    std::array<juce::Rectangle<int>, viewerCount> viewers; // TOP, SIDE, 3D, left to right
    juce::Rectangle<int> hotcue;                       // the HOTCUES tile, right of the viewers
    juce::Rectangle<int> hotcuePads, listen;           // inside it: the pads, LISTEN EVENT under them
    std::array<juce::Rectangle<int>, tiles> workflow;  // the tiles, left to right

    juce::Rectangle<int> tile(Tile t) const { return workflow[(size_t)t]; }
    juce::Rectangle<int> viewer(Viewer v) const { return viewers[(size_t)v]; }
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

// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
// The PLAY page as mirrored decks (mockup play-mirrored, approved 2026-12-09): the key row across the top
// (PLAY, EDIT, the output pots, the gear key), under it two framed decks, A at the left and B its mirror image
// at the right, then a divider and the library across the bottom. A frame holds its deck's column (title, mode bar, stem
// lanes, overview, tempo row, hot cue row) and its half of the middle (the polar viewer with the 3D keys over
// the deck's mixer tiles), the middle on the inner side, next to the other deck. One gap everywhere: window and
// header, frame and frame, frame and its tiles, tile and tile. Pure: rows that hold text are font lines, the
// rest shares of what they hang on; deck B is deck A mirrored about the page's centre line. Also the decks'
// blobs (their events at their playheads). No window, no pixel literals.
#pragma once

#include <StemDirection.h>
#include <a3t/Events.h>

#include <juce_graphics/juce_graphics.h>

#include <array>
#include <optional>
#include <vector>

namespace dualview
{
constexpr int decks = 2;

// The one gap (the mockup's 8 units at 1080p), and a frame's border of it.
constexpr float gapLines = 0.3f, borderOfGap = 0.25f;
// Rows that hold text, in font lines: the key row; a deck's title; its S|O switch's tile in the mixer; the
// overview; and one key (every key of every tile is this high; its width is a share of the column).
constexpr float keyLines = 1.46f; // the one key height of every key on the PLAY page
constexpr float headerLines = keyLines, titleLines = 1.6f, modeSwitchLines = 1.5f, overviewLines = 2.0f;
// A tile of keys: two key columns, each side and between them the one gap, so a tile of `rows` key rows is
// rows * key + (rows + 1) gaps high.
constexpr int tileKeyColumns = 2, tileRows = 4;
// Shares: the middle of a frame's inner width; the stem controls of the deck's column (the inner side of
// its lanes); the volume
// tile's and the outer column's each of the mixer's width less its gaps (the EQ tile takes the rest); the
// filter tile takes what the S|O tile leaves of the outer column.
constexpr float middleShare = 0.29f, laneControlsShare = 0.13f, volumeTileShare = 0.365f;
// The divider: the frames' share of what the header leaves (less the divider's gap), at first and as
// dragged; the frames keep at least a line a stem lane under their fixed rows, the library its strip and a
// few rows (decided 2026-12-09: the divider stops there, no pane collapses).
constexpr float defaultDeckShare = 0.64f, minLaneLines = 4.0f, minLibraryLines = 5.0f;
// The filter tile keeps this many lines (its pot over FX and HP).
constexpr float minFilterLines = 3.0f;

// One deck's frame and what it holds, in the page's coordinates.
struct Deck
{
    juce::Rectangle<int> frame;        // the coloured frame (A orange, B blue), its border inside
    juce::Rectangle<int> column;       // the deck's column, on the outer side
    juce::Rectangle<int> middle;       // the deck's half of the middle, on the inner side
    juce::Rectangle<int> title;        // letter, title, time / length, bar
    juce::Rectangle<int> modes;        // the S|O switch (STEMS | ORIGINAL), between WIDTH and FILTER
    juce::Rectangle<int> strip;        // the stems' waveforms, the outer part of the stem tile
    juce::Rectangle<int> laneControls; // the stems' pot, M and S, the inner part of the stem tile
    juce::Rectangle<int> overview;
    // The four tiles of keys under the overview, outer to inner (deck A: left to right): 3D events, HOTCUE,
    // PITCH, PLAY; bottom aligned, tileRows key rows high, alike.
    juce::Rectangle<int> shotTile, hotTile, pitchTile, playTile;
    juce::Rectangle<int> polar;        // the polar viewer's tile, the sphere alone
    juce::Rectangle<int> sphere;       // square, centred in the polar tile
    juce::Rectangle<int> volume;       // the mixer's inner tile: the volume fader over one wide meter
    juce::Rectangle<int> eq;           // GAIN, HI, MID, LOW
    juce::Rectangle<int> filter;       // FILTER over FX and HP, under the S|O tile
};

struct Layout
{
    int gap = 0, border = 0;
    int keyWidth = 0, keyHeight = 0; // the one key size of every tile
    juce::Rectangle<int> header; // PLAY, EDIT | MAIN, BOOTH, PHONES, MIX | the gear key
    juce::Rectangle<int> gear;   // square, at the header's right end
    Deck deck[decks];
    juce::Rectangle<int> divider; // the gap between the frames and the library, its grip in the middle
    juce::Rectangle<int> library;
};

// A tile of `rows` key rows: its height (the keys, and the gap between and around them).
int tileHeight(const Layout&, int rows);

// `page`: what the window gives the page; `lineHeight`: the font's line, the text rows' unit; `deckShare`:
// where the divider sits (clampDeckShare'd, then held inside the panes' limits).
Layout layoutFor(juce::Rectangle<int> page, int lineHeight, float deckShare = defaultDeckShare);
// Between 0 and 1; anything not a number (a hand-edited file) the default.
float clampDeckShare(float);
// The share whose divider's top is at `dividerY` (a drag), clamped.
float deckShareFor(juce::Rectangle<int> page, int lineHeight, int dividerY);

// The deck whose frame holds `point`; -1 for the header, the divider, the library and anything else.
int deckAt(const Layout&, juce::Point<int> point);

// One stem blob: stem `stem` of deck `deck` (0 = A) at `direction`, in degrees.
struct Blob
{
    int deck = 0;
    int stem = 0;
    StemDirection direction;
};

// What a deck contributes: its events (sorted as a3t sorts them), how many stems it has (0: no track
// loaded, no blobs) and its playhead in beats (none without a grid: the stems stay at their homes).
// `played`: where the deck's spatial engine plays each stem now (DeckMotion::posePlayed, what the
// encoders get: setpos homes and the shots' movement); when given, those are the blobs, so the
// picture is where the sound is. Empty (no spatial engine): the events' poses at the playhead.
struct DeckInput
{
    const std::vector<a3t::Event>* events = nullptr;
    int stemCount = 0;
    std::optional<double> beat;
    std::vector<StemDirection> played;
    // Each stem's lane width (its W pot, the live setting the engine falls back to): the width where no width event
    // is in force. Empty: the format's default.
    std::vector<double> laneWidths;
};

// Deck A's stems, then deck B's, each where its deck plays it (or its own events put it at its own
// playhead).
std::vector<Blob> blobsFor(const std::array<DeckInput, decks>&);
// One deck's own: what its sphere shows (each deck has one in the dual view).
std::vector<Blob> blobsFor(const DeckInput&, int deck);
// Where each of the deck's stems is: the poses its spatial engine plays, else its events' at the playhead.
// Empty without events. The EDIT page's polar view shows these too.
std::vector<StemDirection> directionsFor(const DeckInput&);

struct Point
{
    double azimuth = 0.0, elevation = 0.0;
};
struct PairEnds
{
    Point left, right;
};
// Where the pair's L and R sit: half the width either side of the direction, in the pair's own plane
// turned with it (IEM's StereoEncoder, as a3-library's StemViewer draws them).
PairEnds pairEnds(const StemDirection&);
} // namespace dualview

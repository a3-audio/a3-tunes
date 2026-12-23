// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
// The PLAY page as mirrored decks (mockup play-mirrored 2026-12-09, its grid since "Raised", 2026-12-23): the key row
// across the top, under it two framed decks, A at the left and B its mirror image at the right, then a divider and the
// library across the bottom. In a frame the title runs across the deck; under it the deck's column (lanes, overview,
// four tiles of keys) and, on the inner side, the middle (the polar view level with the lanes, the mixer's tiles under
// it). One gap everywhere: window and header, frame and tiles, tile and tile, a tile and what it holds, key and key.
// Pure: rows that hold text are font lines, the rest shares of what they hang on; deck B is deck A mirrored about the
// page's centre line. Also the decks' blobs (their events at their playheads). No window, no pixel literals.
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

// The one gap (7 px at the window's line of 24), and a frame's border of it.
constexpr float gapLines = 0.3f, borderOfGap = 0.25f;
// Rows that hold text, in font lines: every key, the header and a deck's title alike; the overview with its tile.
constexpr float keyLines = 1.58f, headerLines = keyLines, titleLines = keyLines, overviewLines = 2.33f;
// A tile of keys: two key columns, each side and between them the one gap, so a tile of `rows` key rows is
// rows * key + (rows + 1) gaps high.
constexpr int tileKeyColumns = 2, tileRows = 4, padRows = 4;
// Shares: the middle of a frame's inner width; the stem controls of what the lanes' tile holds; the volume's and the
// EQ's tile of the mixer's width less its gaps (FILTER takes the rest); the tempo in the title, of the column.
constexpr float middleShare = 0.30f, laneControlsShare = 0.13f, volumeShare = 0.41f, eqShare = 0.26f, titleTempoShare = 0.34f;
// S|O in the title, of the title's height.
constexpr float modesWidthShare = 2.0f;
// The divider: the frames' share of what the header leaves (less the divider's gap); the frames keep at least a line a
// stem lane under their fixed rows, the library its strip and a few rows (decided 2026-12-09: the divider stops there,
// no pane collapses).
constexpr float defaultDeckShare = 0.64f, minLaneLines = 4.0f, minLibraryLines = 5.0f;

// The title across a deck, from its outer end inwards.
struct TitleParts
{
    juce::Rectangle<int> letter, name, tempo; // over the column
    juce::Rectangle<int> time, modes;         // over the middle; `modes`: the S|O switch
};

// One deck's frame and what it holds, in the page's coordinates.
struct Deck
{
    juce::Rectangle<int> frame;        // the coloured frame (A orange, B blue), its border inside
    juce::Rectangle<int> column;       // under the title, on the outer side
    juce::Rectangle<int> middle;       // under the title, on the inner side, next to the other deck
    juce::Rectangle<int> title;        // a tile across the whole deck
    TitleParts titleParts;
    juce::Rectangle<int> lanes;        // the stem tile; in it:
    juce::Rectangle<int> strip;        // the stems' waveforms, its outer part
    juce::Rectangle<int> laneControls; // the stems' pots, M and S, its inner part
    juce::Rectangle<int> overviewTile, overview; // the tile and the waveform in it
    // The four tiles of keys under the overview, outer to inner (deck A: left to right): 3D events, HOTCUE, PITCH with
    // LOOP, PLAY; tileRows key rows high. `jumpTile`: BEAT JUMP's place under the pads (empty without it), the two and
    // their gap as high as the other tiles.
    juce::Rectangle<int> shotTile, hotTile, jumpTile, pitchTile, playTile;
    juce::Rectangle<int> polar;        // the polar view's tile: a square, level with the lanes
    juce::Rectangle<int> sphere;       // in it, a gap from each side
    juce::Rectangle<int> volume, eq, filter; // the mixer's tiles, inner to outer, all that is left under the polar tile
    juce::Rectangle<int> phonesKey;          // the channel's headphone key: at the filter tile's bottom, on the keys' last row
};

struct Layout
{
    int gap = 0, border = 0;
    int keyWidth = 0, keyHeight = 0; // the one key size of every tile
    int padHeight = 0;               // a hot cue pad's: lower than a key where BEAT JUMP stands under the pads
    juce::Rectangle<int> header; // the tabs, SHIFT, QUANTIZE | MAIN, BOOTH, PHONES, MIX | the gear key
    juce::Rectangle<int> gear;   // square, at the header's right end
    Deck deck[decks];
    juce::Rectangle<int> divider; // the gap between the frames and the library, its grip in the middle
    juce::Rectangle<int> library;
};

// A tile of `rows` key rows: its height (the keys, and the gap between and around them).
int tileHeight(const Layout&, int rows);

// `page`: what the window gives the page; `lineHeight`: the font's line, the text rows' unit; `deckShare`: where the
// divider was dragged to (clampDeckShare'd, then held inside the panes' limits), none while nobody has: then the frames
// are at least high enough for a polar view that fills the middle. `beatJump`: BEAT JUMP has its place under the pads.
Layout layoutFor(juce::Rectangle<int> page, int lineHeight, std::optional<float> deckShare = {}, bool beatJump = false);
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

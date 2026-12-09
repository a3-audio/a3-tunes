// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
// The PLAY tab as a dual view, as rekordbox lays two decks out: deck A at the left, deck B at the
// right, the spatial viewer square in the middle with the desk under it. Pure: the layout is shares
// of the page it is given (and font lines for the two rows that hold text), the blobs are the
// decks' events at their playheads. No window, no pixel literals.
#pragma once

#include "PlayLayout.h"

#include <StemDirection.h>
#include <a3t/Events.h>

#include <juce_graphics/juce_graphics.h>

#include <array>
#include <optional>
#include <vector>

namespace dualview
{
constexpr int decks = 2;

// Rows that hold text, in font lines (the same two rows the EDIT page keeps across the top).
constexpr float deckHeaderLines = 2.0f, hotCuePadLines = 1.7f, pageGapLines = 0.3f;
// Shares of the page: the middle column's width; the height of the slot the sphere sits in at the
// top of the middle column (the desk takes the rest); and of a deck column what is left under its
// header and pads, the overview's.
constexpr float middleWidthShare = 0.30f, sphereSlotShare = 0.42f, overviewShare = 0.15f;
// SPLIT: the band of the page the decks, the sphere and the desk keep (the library gets the rest);
// at 1080p it leaves a stem lane about two font lines (the mockup's 52 px). BROWSE: a deck's overview,
// of the page. SPLIT's sphere sits left of the desk, this share of the middle wide at most.
constexpr float splitDeckShare = 0.41f, browseOverviewShare = 0.07f, splitSphereWidthShare = 0.4f;
// A deck's row of 3D event keys under its overview (DECKS), in font lines; the stems' pot, M and S at the
// left of the lanes, a share of the deck's column (DECKS stacks them, SPLIT lines them up: wider).
constexpr float deckShotLines = 1.8f, laneControlsShare = 0.1f, splitLaneControlsShare = 0.14f;
// A deck's tempo row under its event keys (DECKS; mockup play-tempo-row), in font lines: the keys and the
// readout on two (the readout's BPM over its percentage), the fader under them on a line and a half of its
// own, across the column (2026-12-09: on the keys' line it had ~80 px at 1366x768).
constexpr float deckTempoKeyLines = 2.0f, deckTempoFaderLines = 1.5f;
constexpr float deckTempoLines = deckTempoKeyLines + deckTempoFaderLines;

struct Layout
{
    juce::Rectangle<int> deck[decks];     // the whole column of a deck
    juce::Rectangle<int> header[decks];
    juce::Rectangle<int> pads[decks];
    juce::Rectangle<int> laneControls[decks]; // the stems' pot, M and S, left of the strip
    juce::Rectangle<int> strip[decks];    // the zoomed strip
    juce::Rectangle<int> overview[decks]; // the whole track, under the strip
    juce::Rectangle<int> shots[decks];    // the deck's 3D event keys, under its overview (DECKS only)
    juce::Rectangle<int> tempo[decks];    // the deck's tempo row, under its event keys (DECKS only)
    juce::Rectangle<int> middle;          // the column between the decks
    juce::Rectangle<int> sphere[decks];   // a deck's own sphere, square: A left of B in the middle (DECKS)
    juce::Rectangle<int> deskChannel[decks]; // a deck's channel of the desk, under its sphere and as wide
    juce::Rectangle<int> mixer;           // the desk: both channels
    juce::Rectangle<int> browser;         // the library under the decks (SPLIT, BROWSE); empty for DECKS
};

// `page` is what the bars leave; `lineHeight` is the font's line, the rows' unit. DECKS lays the page
// out as the mockup play-deck-columns: per deck header, pads, its stem lanes (controls at their left),
// overview and its row of 3D event keys; in the middle two spheres side by side with the desk's two
// channels under them. SPLIT gives the decks, the spheres and the desk a band across the top (no event
// keys; the spheres one over the other left of the desk there) and the library the page under it; BROWSE
// keeps a deck's header, pads and overview (no lanes, no spheres, no desk: those rects are empty) and
// gives the library the rest.
Layout layoutFor(juce::Rectangle<int> page, int lineHeight, PlayLayout = PlayLayout::decks);

// The deck whose column (header, pads, lanes, overview) holds `point`; -1 for the middle, the browser
// and anything else.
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
};

// Deck A's stems, then deck B's, each where its deck plays it (or its own events put it at its own
// playhead).
std::vector<Blob> blobsFor(const std::array<DeckInput, decks>&);
// One deck's own: what its sphere shows (each deck has one in the dual view).
std::vector<Blob> blobsFor(const DeckInput&, int deck);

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

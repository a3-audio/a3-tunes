// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
// The colours of a3tunes-gui: StemDeck's palette (its Theme.h), so a track looks the same in the
// editor and on the deck.
#pragma once

#include "CueRoles.h"

#include <juce_graphics/juce_graphics.h>

namespace palette
{
inline const juce::Colour background{0xff121315};
inline const juce::Colour panel{0xff1c1d20};
inline const juce::Colour key{0xff26282c}; // a key's face on a tile of panel colour
inline const juce::Colour outline{0xff34363b};
// A knob's raised body (StemDeck's knob): lighter at the top, darker below.
inline const juce::Colour knobBodyTop{0xff3a3d42};
inline const juce::Colour knobBodyBottom{0xff222428};
inline const juce::Colour text{0xffdcdcdc};
inline const juce::Colour textDim{0xff8b8e94};
inline const juce::Colour playhead{0xffdcdcdc};
inline const juce::Colour selected{0xffff8a3d}; // orange
inline const juce::Colour original{0xffb7bac0};
// A phrase flag on the strip's label strip (the mockup's green section tag); cues use `selected`.
inline const juce::Colour section{0xff3ec27f};
// The thumbs-up: GOOD lit on tile 1, and the mark on a block the maintainer approved (same green as `section`).
inline const juce::Colour good = section;
// Record: the armed REC key and the blob it moves; idle, the key keeps a dark red ground so it is
// found by its colour before it is armed (the mockup's --rec).
inline const juce::Colour rec{0xffe0566b};
inline const juce::Colour recIdle{0xff3a1c26};
inline const juce::Colour recIdleText{0xffffd0d6};

// Letters on a key that deletes: `rec` lightened until it reads on a key's face.
inline const juce::Colour deleteInk{0xffee8795};

// ---- Surfaces: what is pressed is raised, what is read or typed into is sunken (KeyFace.h, Surface.h) ----
inline const juce::Colour keyTop = outline; // a raised face runs from here down to `key`
inline const juce::Colour keyHoverTop{0xff3f4247}, keyHoverBottom{0xff303237};
inline const juce::Colour keyPressed{0xff4c4f53}; // the bottom of a held face: the gradient turned over
inline const juce::Colour keyHereTop{0xff54575b}, keyHereBottom = keyHoverTop; // the page or view shown now
inline const juce::Colour inkBright{0xffffffff}; // on a held key, on "here" and on a selected row
inline const juce::Colour seat = background;     // the dark ring round every raised part
inline const juce::Colour edgeLight = text.withAlpha(0.16f);
inline const juce::Colour well{0xff08090a};
inline const juce::Colour wellLip = text.withAlpha(0.09f);
inline const juce::Colour focusLine = original; // round the field that is typed into
// The part of a whole track that the lanes over it show: a frame, and a veil in it.
inline const juce::Colour viewFrame = text.withAlpha(0.7f), viewVeil = text.withAlpha(0.1f);
inline const juce::Colour panelTop{0xff212327}, panelBottom{0xff1a1b1e};
inline const juce::Colour panelEdge = text.withAlpha(0.07f);
// Small greys that are drawn, not pressed: the dashes of an empty place, a number's badge, a grip.
inline const juce::Colour mark{0xff5d6066};
// A list row's ground, flat and from edge to edge.
inline const juce::Colour rowOdd = background, rowHover = key, rowSelected = keyHoverTop;

// What a lit key says. `lit`: on, and no more than that (QUANTIZE, SHIFT, a stem's S); neutral, since orange is CUE and
// deck A (decided 2026-12-23).
inline const juce::Colour lit = original;
inline const juce::Colour cue = selected;
inline const juce::Colour play = section;
// The end is near: a deck's remaining time, and the edge round its overview.
inline const juce::Colour endWarning = selected;
// LISTEN EVENT while it loops: its own green, lighter.
inline const juce::Colour listening{0xff6bd09d};

// ---- The desk: knobs, the fader and the meters (DeskLook.h, DeskMeter.h) ----
// A knob under the mouse; held, the same two turned over.
inline const juce::Colour knobHoverTop = keyPressed, knobHoverBottom{0xff2b2d31};
// The meter's zones bottom up, as the a3-desk's LEDs.
inline const juce::Colour meterLow{0xff5fd47a}, meterMid{0xffe6d23a}, meterHigh{0xfff09a3a}, meterHot{0xffe5483f};
inline const juce::Colour clipLit{0xffff5a50}, clipDark = recIdle;
inline const juce::Colour faderSlot{0xff050506}; // also the seat round the cap
// The fader's cap, brushed metal top to bottom: band, groove, band, and a groove that falls into shadow.
inline const juce::Colour capTop{0xffa3a198}, capBand{0xff9d9b92}, capGroove{0xff5f5d57}, capGrooveEnd{0xff98968d},
    capFall{0xff75736b}, capFoot{0xff403e3a};
inline const juce::Colour capLineSeat{0xff1b1a18}; // the dark round the line in the deck's colour

// The ground inside the PLAY page's frames (the decks', the library's), a shade above the background.
inline const juce::Colour frameGround{0xff16171a};

// The two decks wherever a deck is named (the headers' letters, the library's badges, each deck's
// sphere rim and legend, the frame, the channel): A orange, the selection's own orange (decided 2026-12-09:
// one colour for A everywhere), B blue (mockup play-mirrored, everywhere too).
inline const juce::Colour deckA = selected;
inline const juce::Colour deckB{0xff4da3ff};
// A loop's overlay on the deck lanes (mockup play-mirrored): the same blue, drawn translucent.
inline const juce::Colour loop{0xff4da3ff};

// The CUE page's swatches for a cue's colour: the cue roles' colours (CueRoles.h, the one cue palette), in
// the order a track runs through them; repeated past the last.
inline juce::Colour cueColour(int index)
{
    using cueroles::Role;
    static const Role roles[] = {Role::intro, Role::phrase, Role::build, Role::drop, Role::breakdown, Role::outro};
    constexpr int count = (int)(sizeof(roles) / sizeof(roles[0]));
    return juce::Colour(cueroles::colourOf(roles[((index % count) + count) % count]));
}
constexpr int cueColours = 6;

// StemDeck's stem colours, repeated for files with more than four stems.
inline juce::Colour stem(int slot)
{
    static const juce::Colour colours[] = {juce::Colour(0xffe8a33d), juce::Colour(0xff4fb3bf),
                                           juce::Colour(0xffd06a86), juce::Colour(0xff8f9bd6)};
    return colours[((slot % 4) + 4) % 4];
}
// A tag group's marker (mockup tunes-tags): muted, only ever a small dot beside the group's name, never a fill.
inline juce::Colour tagGroup(int index)
{
    static const juce::Colour colours[] = {juce::Colour(0xffb9a06a), juce::Colour(0xff6fa6b0), juce::Colour(0xffa98bb8),
                                           juce::Colour(0xff8aab7a), juce::Colour(0xffb88a7a), juce::Colour(0xff8a94b8)};
    return colours[((index % 6) + 6) % 6];
}
} // namespace palette

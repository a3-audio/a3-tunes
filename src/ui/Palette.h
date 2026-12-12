// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
// The colours of a3tunes-gui: StemDeck's palette (its Theme.h), so a track looks the same in the
// editor and on the deck.
#pragma once

#include <juce_graphics/juce_graphics.h>

namespace palette
{
inline const juce::Colour background{0xff121315};
inline const juce::Colour panel{0xff1c1d20};
inline const juce::Colour key{0xff26282c}; // a key's face on a tile of panel colour
inline const juce::Colour outline{0xff34363b};
inline const juce::Colour text{0xffdcdcdc};
inline const juce::Colour textDim{0xff8b8e94};
inline const juce::Colour playhead{0xffdcdcdc};
inline const juce::Colour selected{0xffff8a3d}; // orange
inline const juce::Colour original{0xffb7bac0};
// A phrase flag on the strip's label strip (the mockup's green section tag); cues use `selected`.
inline const juce::Colour section{0xff3ec27f};
// Record: the armed REC key and the blob it moves; idle, the key keeps a dark red ground so it is
// found by its colour before it is armed (the mockup's --rec).
inline const juce::Colour rec{0xffe0566b};
inline const juce::Colour recIdle{0xff3a1c26};
inline const juce::Colour recIdleText{0xffffd0d6};

// The ground inside the PLAY page's frames (the decks', the library's), a shade above the background.
inline const juce::Colour frameGround{0xff16171a};

// The two decks wherever a deck is named (the headers' letters, the library's badges, each deck's
// sphere rim and legend, the frame, the channel): A orange, the selection's own orange (decided 2026-12-09:
// one colour for A everywhere), B blue (mockup play-mirrored, everywhere too).
inline const juce::Colour deckA = selected;
inline const juce::Colour deckB{0xff4da3ff};
// A loop's overlay on the deck lanes (mockup play-mirrored): the same blue, drawn translucent.
inline const juce::Colour loop{0xff4da3ff};

// StemDeck's stem colours, repeated for files with more than four stems.
inline juce::Colour stem(int slot)
{
    static const juce::Colour colours[] = {juce::Colour(0xffe8a33d), juce::Colour(0xff4fb3bf),
                                           juce::Colour(0xffd06a86), juce::Colour(0xff8f9bd6)};
    return colours[((slot % 4) + 4) % 4];
}
} // namespace palette

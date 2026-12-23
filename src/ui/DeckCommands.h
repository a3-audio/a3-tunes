// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "DeckEngine.h"
#include "DeckLamps.h"

#include <CuePlay.h>
#include <PlayerTransport.h>

#include <array>
#include <functional>

// What a deck's keys do, called alike by the screen's keys, the keyboard and later a controller; no key holds logic of
// its own. Each function that gets keys adds its calls here. CUE and PLAY: a3-deck's CuePlay, as on a CDJ-3000. Message
// thread.
class DeckCommands
{
public:
    explicit DeckCommands(DeckEngine&);

    void play(int deck);
    // CUE's press and its release. A second press while held, or a release without one, is none: every touch arrives
    // twice, and the keyboard and the screen may hold it at once.
    void cue(int deck, bool down);
    // The window lost the keyboard: no release would come any more, and a held preview would play on.
    void releaseCues();
    // A start that is not PLAY's (a hot cue, LISTEN, the Auto-DJ): a held CUE no longer stops the deck. Its
    // caller has moved the playhead and shows the change: no onChange.
    void start(int deck);

    // PLAY's playing. A CUE preview sounds and moves the playhead too, but the deck counts as standing: PLAY still
    // starts it, and the Auto-DJ neither mixes because of it nor takes its end for a pause.
    bool playing(int deck) const;

    // `seconds`: a steady clock, for a blink with no deck's beat to follow.
    DeckLamps lamps(int deck, double seconds) const;

    // After PLAY and CUE; `moved`: the playhead jumped or set off, so the views follow it again.
    std::function<void(int deck, bool moved)> onChange;

private:
    struct Keys
    {
        CuePlay cuePlay;
        int load = 0; // the deck's load the press belongs to
    };

    bool previewing(int deck) const;
    void run(int deck, const std::function<void(CuePlay&, TransportDeck&)>& command);

    DeckEngine& engine;
    std::array<Keys, DeckEngine::decks> keys;
};

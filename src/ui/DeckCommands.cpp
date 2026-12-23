// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "DeckCommands.h"

#include <BeatBlink.h>

namespace
{
beatblink::Deck blinkOf(const StemDeckPlayer& player)
{
    const auto grid = player.getBeatGrid();
    beatblink::Deck deck;
    deck.playing = player.isPlaying();
    deck.bpm = grid.isValid() ? grid.bpm : 0.0;
    deck.firstBeat = grid.firstBeat;
    deck.position = player.getPosition();
    deck.rate = player.getSpeed();
    return deck;
}
} // namespace

DeckCommands::DeckCommands(DeckEngine& decks) : engine(decks) {}

void DeckCommands::play(int deck)
{
    run(deck, [](CuePlay& cuePlay, TransportDeck& transport) { cuePlay.playPressed(transport); });
}

void DeckCommands::cue(int deck, bool down)
{
    run(deck, [down](CuePlay& cuePlay, TransportDeck& transport) {
        down ? cuePlay.cueDown(transport) : cuePlay.cueUp(transport);
    });
}

void DeckCommands::releaseCues()
{
    for (int d = 0; d < DeckEngine::decks; ++d)
        if (keys[(size_t)d].cuePlay.isCueHeld())
            cue(d, false);
}

void DeckCommands::start(int deck)
{
    keys[(size_t)deck].cuePlay.reset();
    engine.deck(deck).player().play();
}

bool DeckCommands::playing(int deck) const
{
    return engine.deck(deck).player().isPlaying() && !previewing(deck);
}

// A load since the press ended the preview: the deck stands at the new track's start.
bool DeckCommands::previewing(int deck) const
{
    const auto& pressed = keys[(size_t)deck];
    return pressed.cuePlay.isPreviewing() && pressed.load == engine.deck(deck).loadGeneration();
}

DeckLamps DeckCommands::lamps(int deck, double seconds) const
{
    const auto& player = engine.deck(deck).player();
    DeckLamps lamps;
    lamps.play = cuelight::playLight(player.isLoaded(), playing(deck));
    lamps.cue = cuelight::cueLight(player.isLoaded(), player.isPlaying(), keys[(size_t)deck].cuePlay.isCueHeld(),
                                   player.getPosition(), player.getCuePoint());
    lamps.beatOn = beatblink::isOn(beatblink::beatFor(blinkOf(player), blinkOf(engine.deck(1 - deck).player()), seconds));
    return lamps;
}

void DeckCommands::run(int deck, const std::function<void(CuePlay&, TransportDeck&)>& command)
{
    auto& host = engine.deck(deck);
    auto& player = host.player();
    auto& pressed = keys[(size_t)deck];
    if (pressed.load != host.loadGeneration())
        pressed.cuePlay.reset();
    pressed.load = host.loadGeneration();

    const auto stood = !player.isPlaying();
    const auto seeks = player.seeks();
    PlayerTransport transport(player);
    command(pressed.cuePlay, transport);
    if (onChange)
        onChange(deck, player.seeks() != seeks || (stood && player.isPlaying()));
}

// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "DeckDome.h"

#include "Mixer.h"

DeckDome::DeckDome(SphereView& view, const Mixer& desk, int deckIndex) : sphere(view), mixer(desk), deck(deckIndex)
{
}

void DeckDome::show(const void* track, const std::vector<StemDirection>& stems, int selectedStem, double position, double now)
{
    if (track != shownTrack || tail::playheadJumped(lastPosition, position, now - lastShown))
        memory.clear();
    shownTrack = track;
    lastPosition = position;
    lastShown = now;
    memory.take(stems, now);

    std::vector<bool> silent;
    for (int stem = 0; stem < (int)stems.size(); ++stem)
        silent.push_back(stem < Mixer::stems && mixer.stemSilenced(deck, stem));
    sphere.setDirections(stems);
    sphere.setSelectedStem(selectedStem);
    sphere.setMuted(std::move(silent));
    sphere.setTails(memory.tails(now));
}

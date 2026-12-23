// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "TailMemory.h"

class Mixer;

// Feeds a deck's own sphere on LIVE (a SphereView in the dome look): its stems, the selected one, which of
// them are silent on the desk, and the tails it remembers for them.
class DeckDome
{
public:
    DeckDome(SphereView&, const Mixer&, int deck);

    // `track`: what tells one loaded track from another (null: none); `position`: the playhead, `now`: the
    // clock, both in seconds.
    void show(const void* track, const std::vector<StemDirection>&, int selectedStem, double position, double now);

private:
    SphereView& sphere;
    const Mixer& mixer;
    const int deck;
    tail::Memory memory;
    const void* shownTrack = nullptr;
    double lastPosition = 0.0, lastShown = 0.0;
};

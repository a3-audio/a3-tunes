// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
// MASTER between Tunes' two decks (plan tunes-tempo-sync-master, step 3), local only: which deck leads
// the synced one. At most one; -1 for none. Pure.
//   - a pressed MASTER wins, and hands over from the other deck;
//   - pressing MASTER on the master turns it off, and it stays off (no lone-deck rule) until pressed again;
//   - a master that stops while the other deck plays hands over to it (a CDJ-3000's rule);
//   - otherwise the master stays, playing or not;
//   - with none, the only playing deck becomes master (automatic, exactly one deck playing).
#pragma once

#include <array>

namespace master
{
constexpr int decks = 2;
using Playing = std::array<bool, decks>;

// The rule of a3-stemdeck's chooseMaster (Source/MasterDeck.cpp), which a3-deck does not hold; the same
// arguments: `pressed` a deck (0, 1) or -1 for none, `current` the master or -1, `automatic` the lone-deck
// rule allowed.
int choose(int pressed, Playing playing, int current, bool automatic);
} // namespace master

class MasterState
{
public:
    int master() const { return current; }
    bool isMaster(int deck) const { return current == deck; }
    void press(int deck, master::Playing);
    // Every tick: the handover and the lone-deck rule.
    void update(master::Playing);

private:
    int current = -1;
    bool turnedOff = false;
};

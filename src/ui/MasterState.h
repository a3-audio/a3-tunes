// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
// MASTER between Tunes' two decks (plan tunes-tempo-sync-master, step 3), local only: which deck leads
// the synced one. At most one; -1 for none. The rule is a3-deck's chooseMaster (MasterChoice.h), the one
// StemDeck uses. This adds the state around it: pressing MASTER on the master turns it off, and it stays
// off (no lone-deck rule) until pressed again -- StemDeck's `masterTurnedOff`.
#pragma once

#include <array>

namespace master
{
constexpr int decks = 2;
using Playing = std::array<bool, decks>;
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

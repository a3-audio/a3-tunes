// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "MasterState.h"

#include <cstddef>

namespace master
{
int choose(int pressed, Playing playing, int current, bool automatic)
{
    if (pressed == 0 || pressed == 1)
        return pressed == current ? -1 : pressed; // pressed on the master: off

    if (current == 0 || current == 1)
    {
        const auto other = 1 - current;
        return !playing[(std::size_t)current] && playing[(std::size_t)other] ? other : current;
    }

    if (automatic && playing[0] != playing[1])
        return playing[0] ? 0 : 1;

    return -1;
}
} // namespace master

void MasterState::press(int deck, master::Playing playing)
{
    current = master::choose(deck, playing, current, !turnedOff);
    turnedOff = current < 0;
}

void MasterState::update(master::Playing playing)
{
    current = master::choose(-1, playing, current, !turnedOff);
}

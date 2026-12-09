// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "MasterState.h"

#include "MasterChoice.h"

void MasterState::press(int deck, master::Playing playing)
{
    current = chooseMaster(deck, playing, current, !turnedOff);
    turnedOff = current < 0;
}

void MasterState::update(master::Playing playing)
{
    current = chooseMaster(-1, playing, current, !turnedOff);
}

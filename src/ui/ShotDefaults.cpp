// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "ShotDefaults.h"

a3t::Event ShotDefaults::appliedTo(a3t::Event shot) const
{
    shot.shape = shape;
    shot.bars = bars;
    shot.speed = speed;
    shot.reversed = reversed;
    shot.elevBase = elevBase;
    shot.elevDepth = elevDepth;
    shot.elevRate = elevRate;
    shot.elevInvert = elevInvert;
    return shot;
}

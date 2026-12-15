// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "ShotDefaults.h"

#include <MotionLite.h>

void ShotDefaults::press(stemevents::ShotKey key)
{
    // The same four shapes in the same order (EventPanel's toMotion).
    const auto shot = stemevents::afterKey({static_cast<motionlite::Shape>(shape), bars, reversed, speed}, key);
    bars = shot.lengthBars;
    reversed = shot.reversed;
    speed = shot.speed;
}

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

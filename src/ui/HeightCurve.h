// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <a3t/Events.h>

#include <vector>

// What the HEIGHT tile shows of a shot (mockup tunes-edit-workflow, 2026-12-17): the curve its stem's elevation follows
// while it runs, and each pot's value in force. A value the user set is shown as set; an unset one is the shape's own,
// which the deck's engine (motionlite::shapePose) plays, so the tile shows a number instead of AUTO. Pure.
namespace heightcurve
{
struct InForce
{
    double base = 0.0, depth = 0.0, rate = 1.0;
    bool baseOwn = true, depthOwn = true, rateOwn = true; // the shape's own: nobody set it
};

// `home`: the stem's pose where the shot starts.
InForce inForce(const a3t::Event& shot, a3t::StemPose home, int beatsPerBar);
// The elevation in degrees at `samples` even steps from the shot's start to just before its end.
std::vector<float> elevations(const a3t::Event& shot, a3t::StemPose home, int beatsPerBar, int samples);
} // namespace heightcurve

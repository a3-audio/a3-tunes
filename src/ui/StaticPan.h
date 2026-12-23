// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

// How the speakers place what no 3D event moves: the stereo share of each deck (Settings, OUTPUT, Ambisonic,
// "Static Pan"; one for MAIN and BOOTH). In ACN/SN3D: channel 0 is W, channel 1 is Y, positive to the left.
enum class StaticPan
{
    sides, // left at +90 degrees, right at -90, first order: W from L+R, Y from L-R
    mono,  // W alone, from L+R: the same on every speaker of a regular layout
    front, // the pair at the front, 60 degrees wide (IEM's StereoEncoder), at the zone's order
};

// The order a static pan asks the bus for.
constexpr int orderNeeded(StaticPan pan)
{
    return pan == StaticPan::mono ? 0 : pan == StaticPan::sides ? 1 : 3;
}

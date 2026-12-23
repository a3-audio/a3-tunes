// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <algorithm>
#include <array>
#include <optional>

// BEAT JUMP: the playhead by whole beats of the deck's own grid, so its place in the beat, and SYNC with it, stays. Pure:
// how far, or that it cannot; the window moves the player.
namespace beatjump
{
constexpr std::array<int, 6> sizes{1, 2, 4, 8, 16, 32};
constexpr int defaultBeats = 16; // the CDJ-3000's

inline bool isSize(int beats)
{
    return std::find(sizes.begin(), sizes.end(), beats) != sizes.end();
}

// The size a tap on it steps to: the next larger one, after the largest the smallest.
inline int nextSize(int beats)
{
    const auto larger = std::find_if(sizes.begin(), sizes.end(), [beats](int size) { return size > beats; });
    return larger != sizes.end() ? *larger : sizes.front();
}

enum class Direction { back = -1, forward = 1 };

// A deck as a jump sees it, in seconds. `loop`: the running loop, which a jump takes along.
struct Place
{
    struct Loop
    {
        double in = 0.0, out = 0.0;
    };
    double position = 0.0, length = 0.0;
    double bpm = 0.0; // the grid's; 0: none
    std::optional<Loop> loop;
};

// The way in seconds, negative going back; none without a grid, or where the playhead or the loop would leave the track.
inline std::optional<double> shiftSeconds(const Place& place, Direction direction, int beats)
{
    constexpr double rounding = 1e-5; // less than a frame
    if (place.bpm <= 0.0)
        return std::nullopt;
    const auto shift = (int)direction * beats * 60.0 / place.bpm;
    const auto first = place.loop ? std::min(place.loop->in, place.position) : place.position;
    if (first + shift < -rounding || place.position + shift >= place.length)
        return std::nullopt;
    if (place.loop && place.loop->out + shift > place.length + rounding)
        return std::nullopt;
    return shift;
}
} // namespace beatjump

// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <algorithm>
#include <array>
#include <cstddef>

// The sizes in beats a key offers, smallest first (BEAT JUMP's, the beat loop's): one tap steps to the next.
namespace beatsizes
{
template <std::size_t count>
bool isSize(const std::array<int, count>& sizes, int beats)
{
    return std::find(sizes.begin(), sizes.end(), beats) != sizes.end();
}

// The next larger one, after the largest the smallest.
template <std::size_t count>
int next(const std::array<int, count>& sizes, int beats)
{
    const auto larger = std::find_if(sizes.begin(), sizes.end(), [beats](int size) { return size > beats; });
    return larger != sizes.end() ? *larger : sizes.front();
}
} // namespace beatsizes

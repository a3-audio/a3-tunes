// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "BeatSizes.h"

// The beat loop: a loop of a fixed number of beats, set in one press where the playhead is (LoopModel::startBeats).
namespace beatloop
{
constexpr std::array<int, 5> sizes{1, 2, 4, 8, 16};
constexpr int defaultBeats = 4; // a bar

inline bool isSize(int beats) { return beatsizes::isSize(sizes, beats); }
inline int nextSize(int beats) { return beatsizes::next(sizes, beats); }
} // namespace beatloop

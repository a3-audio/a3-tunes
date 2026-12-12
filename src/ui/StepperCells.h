// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <juce_graphics/juce_graphics.h>

// The one stepper of LENGTH and SPEED (2026-12-12): two big keys at the ends, a small readout between. The
// settings box (EDIT) and LIVE's 3D tile lay theirs out the same way.
namespace steppercells
{
constexpr float readoutShare = 0.22f; // of the row's width

struct Cells
{
    juce::Rectangle<int> less, readout, more;
};

inline Cells cellsFor(juce::Rectangle<int> row, int gap)
{
    const auto readoutWidth = juce::roundToInt((float)row.getWidth() * readoutShare);
    const auto keyWidth = (row.getWidth() - readoutWidth - 2 * gap) / 2;
    Cells cells;
    cells.less = row.removeFromLeft(keyWidth);
    cells.more = row.removeFromRight(keyWidth);
    cells.readout = row.reduced(gap, 0);
    return cells;
}
} // namespace steppercells

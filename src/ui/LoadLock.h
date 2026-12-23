// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

// Load Lock (2026-12-23): a deck that plays keeps its track; SHIFT loads anyway. For every load of the DJ's; the
// Auto-DJ is exempt. `playing`: the deck sounds, a held CUE preview too.
namespace loadlock
{
inline bool allows(bool playing, bool lockOn, bool shift)
{
    return !playing || !lockOn || shift;
}
} // namespace loadlock

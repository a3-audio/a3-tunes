// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

// How the 3D preview places a stem (plan 11, Stage 7). full: every stem fully 3D at its pose (the
// setpos/width events'), a shot moving it while it runs. deck: as StemDeck plays it, the stem rests
// in the steady bed and only a shot lifts it to 3D. The third choice, no 3D at all, is the
// transport's 3D switch.
enum class PreviewMode
{
    full,
    deck
};

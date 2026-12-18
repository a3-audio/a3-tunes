// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "EventDocument.h"

#include <a3t/Events.h>

#include <string>

// DUPLICATE INVERTED (maintainer, 2026-12-18: "um ohne Sprung zurücklaufen zu lassen"): a copy of a shot where it ends
// (as DUPLICATE places it) that runs its movement back, so the stem goes on from where the original ended and comes
// back to where it began. The deck's engine (MotionLite) starts every shot at its home, so the copy's home is a start
// position at its beat holding the original's last pose, and where the copy ends the stem's position goes back to what
// held there before (a position again, or a reset when the stem stood on its default). Per shape:
// - ORBIT: the other way round (reversed toggled) from the original's end azimuth: the same circle back, sample for
//   sample.
// - CROSS: its jumps backwards (reversed toggled). A hop is a jump by design; the copy's home is the original's end.
// - SCAT: the engine draws its hits from the seed in order and cannot run them back: the copy repeats them (same seed).
// - RISE and the height wave of every shape: from the original's end height back to its start height. A wave that
//   comes back by itself (whole cycles) is kept as it is; one that ends off its start (rate 1/2, 1/4) gets that end as
//   its base and the way back as its depth (rate 1/2 runs it back exactly; 1/4 and RISE reach the ends, the curve in
//   between is the engine's own). RISE's narrowing starts at the home width again: a RISE ending mid-climb (rate 1/2,
//   1/4) widens at the seam, the engine has no width to start a shot narrowed.
// The width pair is the caller's (widthpair::copy), as DUPLICATE's.
namespace invertedcopy
{
struct Result
{
    a3t::Event copy;
    std::string error;  // why the document refused the copy (nothing changed); empty: done
    std::string notice; // why a position around the copy was refused (the copy stays); empty: none
};

// The copy of `shot` that runs it back, with its start position and the position after it. `lane` is the stem's pose
// where no position holds (the editor's default). Refused (nothing changed) as DUPLICATE is: a shot already where the
// original ends. A position already where the copy ends is the next event's start and stays. The caller groups the
// edits into one undo step.
Result insert(EventDocument&, a3t::Event shot, a3t::StemPose lane, int beatsPerBar);
} // namespace invertedcopy

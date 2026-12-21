// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
// Event rules v5: v4's prepared shots, then the musical events of the server's analysis (AnalyzeResult.h)
// laid over them. Tunes-side, beside a3-analysis' rule sets, which it does not change. Every movement it
// adds is anchored on an analysed event (never on a timer); without an analysis the shots are v4's.
//
//   build-up  -> RISE on the music stem from the build-up's first downbeat, as long as the build-up
//                (at most 8 bars, the rules' RISE_MAX_BARS), climbing 80 degrees above its start
//   roll      -> SCAT on the tops stem from the roll's first downbeat, hopping in eighths, as long as the
//                roll (1 to 4 bars), lifting 30 degrees (LIFT) up to the roll's end
//   drop      -> on the music stem at the drop's downbeat, a bar long (round 2, a3-analysis EventRules/Drops.h): a
//                CROSS, then a SCAT, by turns, hopping at the note value the music's attacks play there; the CROSS
//                swells (SWELL, one shallow wave). Never on the drums: the kick stays put
//   breakdown -> the bass sinks from 15 degrees to the horizon and back (RISE, the azimuth holds), only where
//                no prepared shot of its own runs; drums, music and vocals stay
//
// Where the bars carry attacks, a roll is a chain instead: per stage (rollOver/rollShots) a CROSS at 1/4, a SCAT at
// 1/8, 1/16, 1/32, each the note value its hits play.
//
// Then, on every prepared shot (2026-12-21; a3-analysis EventRules/Percussion.h, Phrases.h, Variety.h, Directions.h):
//   step 3    the drums (tops) hold still in the groove -- kick and backbeat snare share the stem with the hats -- and
//             move only on a deviation (a fill, a roll, a dropped hit, an analysed roll), cut to it, at its hits'
//             note value; a drop in a steady groove moves them no more
//   step 4    the music tells its phrases: each phrase a CROSS hopping a bar at a time, a fast run at its end a
//             short ORBIT; a phrase gives way to an analysed event's shot and takes a prepared one's place
//   variety   no stem moves the same way more than three times in a row
//   places    seeds re-picked so every drum shot starts away from home and from the hit before, every phrase in
//             another sector than the one before (after a run: where the run ended)
//   round 2   (a3-analysis EventRules/Places.h, Percussion.h) the drums move only on a genuine roll; the vocals hold
//             places: a position (setpos) and a STEADY shot per phrase from the beat of its first attack, each in
//             another sector and height, and nothing else moves them; in a breakdown the drums' sparse hits get places
//             too (a position and a STEADY, now and then an ORBIT); where a voice enters on a dropped hit the tops
//             circle once in the bar before it and end at its place. A place ends with a resetpos unless the stem's
//             next place starts there. No place overlaps a hand event of its stem; a stem with a hand position gets none
//   round 3   (a3-analysis EventRules/Sweeps.h, Places.h) the music's sustained, spherical passages (fewer than 8ths,
//             audible) are panned in one piece: slow ORBITs with their height waving, from the first audible beat to
//             the last, each from a position where the one before ended, so nothing jumps inside held audio; an
//             analysed event's shot (a drop's entry, a build-up's RISE) and a hand shot stay, and the sweep goes on
//             after them from where it was. Hops stay where the music plays 8ths or denser. Every vocal chop gets a
//             place of its own, far from the one before, and every voice place starts a beat ahead of the voice
//   plan v6   (a3-analysis EventRules/Brightness.h) where the analysis carries the server's curves, the stems' brightness
//             (spectral centroid per beat) sets the height: a sweep climbs and sinks with it piece by piece, each piece
//             starting where the last ended; a build-up whose brightness climbs before a drop lifts it further, and the
//             drop's CROSS enters at the drop's own brightness; every place sits as high as its stem is bright there.
//             Without curves (or curves that break the contract's shape) nothing changes
// Steps 3 and 4 and rounds 2 and 3 need the bars (Context::bars); without them only variety and the seeds run.
//
// The heights are a3-analysis' EventRules/Heights.h, every number in its RuleConstants.h; none goes below the
// horizon, and between events nothing moves. speedFor is the one place a rule picks a shot's tempo step.
// Starts and lengths come from the events' times on the set's own grid (AnalyzeOnGrid.h), never from the
// server's bar numbers. An event counts at confidence >= 0.5 (the contract's threshold); the analysis' cues are not read here
// (hot-cue suggestions, not movement). A prepared shot
// on the same stem whose span meets the new one gives way to it (it is moved onto the event); a hand
// shot is never touched, and nothing lands within two beats of one on its stem. As every rule set's shots
// (a3-analysis StemRoles.h), none lands where its stem is silent, and the tops (drums) never RISE and ORBIT only as a
// place (round 2).
#pragma once

#include "AnalyzeResult.h"
#include "EventRules/Prepare.h"
#include "TempoAnalysis.h"

#include <a3t/Events.h>

#include <string>
#include <vector>

namespace rulesv5
{
constexpr double minConfidence = 0.5;

struct Context
{
    BeatGrid grid;           // the set's grid: the analysis' times land on its bars
    double lengthBeats = 0;  // nothing starts at or after the track's end
    std::string seedName;    // as the prepared shots' seeds are named
    std::vector<eventrules::KeptSlot> handSlots;
    std::vector<a3t::Event> hand; // the hand events (shots and positions): no place overlaps one on its stem
    const eventrules::Bars* bars = nullptr; // the stems' levels the prepared shots were made from: none, nothing is silent
};


// `prepared`: v4's prepared shots (origin prepared) as a3t events. Returns them with the analysis'
// shots added and the ones they replace removed, in the format's order.
std::vector<a3t::Event> apply(std::vector<a3t::Event> prepared, const analyze::Result& analysis, const Context& context);
} // namespace rulesv5

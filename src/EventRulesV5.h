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
//   drop      -> on the tops stem at the drop's downbeat: CROSS (1 bar) on the first drop, then SCAT
//                (4 bars) and CROSS by turns; every prepared tops CROSS inside the drop swells (SWELL, one
//                wave per 4-bar phrase, a shorter shot one shallower wave)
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
//   step 4    music and vocals tell their phrases: each phrase a held CROSS, a fast run at the music's phrase end a
//             short ORBIT; a phrase gives way to an analysed event's shot and takes a prepared one's place
//   variety   no stem moves the same way more than three times in a row
//   places    seeds re-picked so every drum shot starts away from home and from the hit before, every phrase in
//             another sector than the one before (after a run: where the run ended)
// Steps 3 and 4 need the bars (Context::bars); without them only variety and places run.
//
// The heights are a3-analysis' EventRules/Heights.h, every number in its RuleConstants.h; none goes below the
// horizon, and between events nothing moves. speedFor is the one place a rule picks a shot's tempo step.
// Starts and lengths come from the events' times on the set's own grid (AnalyzeOnGrid.h), never from the
// server's bar numbers. An event counts at confidence >= 0.5 (the contract's threshold); the analysis' cues are not read here
// (hot-cue suggestions, not movement). A prepared shot
// on the same stem whose span meets the new one gives way to it (it is moved onto the event); a hand
// shot is never touched, and nothing lands within two beats of one on its stem. As every rule set's shots
// (a3-analysis StemRoles.h), none lands where its stem is silent, and the tops (drums) never ORBIT or RISE.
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
    const eventrules::Bars* bars = nullptr; // the stems' levels the prepared shots were made from: none, nothing is silent
};


// `prepared`: v4's prepared shots (origin prepared) as a3t events. Returns them with the analysis'
// shots added and the ones they replace removed, in the format's order.
std::vector<a3t::Event> apply(std::vector<a3t::Event> prepared, const analyze::Result& analysis, const Context& context);
} // namespace rulesv5

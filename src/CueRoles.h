// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
// What a hot cue's colour says: its role in the track, the same role the same colour on every track, so a
// glance at the overview reads the track's shape before a pad is pressed (decided 2026-12-20: "intro
// always white, peak always red"). The one palette of cue colours; everything that colours a cue asks here.
//
//   role      colour      why
//   INTRO     white       the first audible sound: where a mix starts, the brightest mark, found first
//   PHRASE    green       a phrase start; also a cue without a role: the CDJ's own cue point green
//   BUILD     yellow      a build-up: caution, the energy is rising
//   DROP      red         the drop, the peak: the hottest place of the track
//   BREAK     blue        a breakdown: the energy falls, cool
//   OUTRO     violet      the last section, where a mix leaves (defined; ANALYZE does not name one yet)
//
// The role is read from the cue's name (roleOfName): ANALYZE's names (AnalyzeCues: INTRO, PHRASE, BUILD,
// DROP, BREAK) and the words a DJ uses for them. A cue with a colour of its own keeps it; one without takes
// its role's (HotCues::colourOfCue); ANALYZE writes the role's colour into the cue (the file's colour text),
// so a deck shows the same.
//
// Measured (tests/CueRolesTest.cpp): every role at least CIEDE2000 20 from every other; every role at least
// 15 from the waveform lanes (the four stem colours and the original's grey: the closest pair is white on the
// grey, 16; the colours stay 18 and more from the stems); every role at least 3:1 on the panel ground (the
// blue is the lowest, 3.8), and its pad letter in dark ink at 4:1 or more (the blue again the lowest, 4.2).
#pragma once

#include <juce_core/juce_core.h>

namespace cueroles
{
enum class Role
{
    manual, // no role: a cue the DJ set and named in words of their own, or did not name
    intro,
    phrase,
    build,
    drop,
    breakdown,
    outro
};

Role roleOfName(const juce::String& name);
// 0xffRRGGBB.
juce::uint32 colourOf(Role);
// "#rrggbb", the file's colour text.
juce::String colourText(Role);
// The analysis's word for the role ("" for manual).
const char* nameOf(Role);
} // namespace cueroles

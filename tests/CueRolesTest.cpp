// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "AnalyzeCues.h"
#include "CueRoles.h"
#include "ColourDifference.h"

#include <gtest/gtest.h>

#include <set>

namespace
{
const cueroles::Role allRoles[] = {cueroles::Role::intro, cueroles::Role::phrase, cueroles::Role::build,
                                   cueroles::Role::drop,  cueroles::Role::breakdown, cueroles::Role::outro};

// The colours a waveform lane is drawn in (ui/Palette.h): the four stems' and the original's grey; and the
// dark ground the strips lie on.
const juce::uint32 laneColours[] = {0xffe8a33d, 0xff4fb3bf, 0xffd06a86, 0xff8f9bd6, 0xffb7bac0};
constexpr juce::uint32 panel = 0xff1c1d20;

// Thresholds of the concept (CueRoles.h): two roles differ by at least this CIEDE2000, a role and a lane by at
// least the lane threshold (white against the original's grey is the closest pair, 16), and a role stands
// on the panel at 3:1 at least (WCAG's figure for a graphical object).
constexpr double rolesApart = 20.0;
constexpr double laneApart = 15.0;
constexpr double onPanel = 3.0;
} // namespace

TEST(CueRoles, TheAnalysisNamesMapToTheirRoles)
{
    EXPECT_EQ(cueroles::roleOfName("INTRO"), cueroles::Role::intro);
    EXPECT_EQ(cueroles::roleOfName("PHRASE"), cueroles::Role::phrase);
    EXPECT_EQ(cueroles::roleOfName("BUILD"), cueroles::Role::build);
    EXPECT_EQ(cueroles::roleOfName("DROP"), cueroles::Role::drop);
    EXPECT_EQ(cueroles::roleOfName("BREAK"), cueroles::Role::breakdown);
    EXPECT_EQ(cueroles::roleOfName("OUTRO"), cueroles::Role::outro);
}

TEST(CueRoles, ANameIsReadWithoutCaseAndWithTheUsualOtherWords)
{
    EXPECT_EQ(cueroles::roleOfName(" drop "), cueroles::Role::drop);
    EXPECT_EQ(cueroles::roleOfName("Peak"), cueroles::Role::drop);
    EXPECT_EQ(cueroles::roleOfName("Breakdown"), cueroles::Role::breakdown);
    EXPECT_EQ(cueroles::roleOfName("build-up"), cueroles::Role::build);
    EXPECT_EQ(cueroles::roleOfName("Buildup"), cueroles::Role::build);
}

TEST(CueRoles, AnyOtherNameIsAManualCue)
{
    EXPECT_EQ(cueroles::roleOfName(""), cueroles::Role::manual);
    EXPECT_EQ(cueroles::roleOfName("vocal in"), cueroles::Role::manual);
    EXPECT_EQ(cueroles::colourOf(cueroles::Role::manual), cueroles::colourOf(cueroles::Role::phrase))
        << "a cue without a role is the CDJ's own cue point green, the phrase's colour";
}

TEST(CueRoles, IntroIsWhiteAndDropIsRed)
{
    const auto channel = [](juce::uint32 argb, int shift) { return (int)((argb >> shift) & 0xff); };
    const auto intro = cueroles::colourOf(cueroles::Role::intro);
    EXPECT_GT(channel(intro, 16), 240);
    EXPECT_GT(channel(intro, 8), 240);
    EXPECT_GT(channel(intro, 0), 240);
    const auto drop = cueroles::colourOf(cueroles::Role::drop);
    EXPECT_GT(channel(drop, 16), 220);
    EXPECT_LT(channel(drop, 8), 80);
    EXPECT_LT(channel(drop, 0), 80);
}

TEST(CueRoles, EveryRoleIsClearlyApartFromEveryOther)
{
    for (const auto a : allRoles)
        for (const auto b : allRoles)
            if (a < b)
                EXPECT_GE(colourdiff::ciede2000(cueroles::colourOf(a), cueroles::colourOf(b)), rolesApart)
                    << cueroles::nameOf(a) << " / " << cueroles::nameOf(b);
}

TEST(CueRoles, EveryRoleIsApartFromTheLanesAndStandsOnTheDarkGround)
{
    for (const auto role : allRoles)
    {
        for (const auto lane : laneColours)
            EXPECT_GE(colourdiff::ciede2000(cueroles::colourOf(role), lane), laneApart)
                << cueroles::nameOf(role) << " / lane " << juce::String::toHexString((int)lane);
        EXPECT_GE(colourdiff::contrastRatio(cueroles::colourOf(role), panel), onPanel) << cueroles::nameOf(role);
    }
}

TEST(CueRoles, TheColourTextIsTheFilesForm)
{
    EXPECT_EQ(cueroles::colourText(cueroles::Role::drop).length(), 7);
    EXPECT_TRUE(cueroles::colourText(cueroles::Role::drop).startsWithChar('#'));
    EXPECT_EQ(cueroles::colourText(cueroles::Role::drop).substring(1).getHexValue32() | (juce::int32)0xff000000,
              (juce::int32)cueroles::colourOf(cueroles::Role::drop));
}

// ANALYZE writes each cue's role colour into the file's cue, so a deck shows the same; the cues it makes are
// not all one colour.
TEST(CueRoles, AnalysisCuesCarryTheirRolesColour)
{
    analyzecues::Context context;
    context.grid.bpm = 120.0;
    context.grid.firstBeat = 0.5;
    context.lengthSeconds = 0.5 + 2.0 * 200;
    const auto barAt = [](int bar) { return 0.5 + 2.0 * bar; };
    const auto event = [&](analyze::EventKind kind, int from, int to) {
        analyze::Event e;
        e.kind = kind;
        e.startBar = from;
        e.endBar = to;
        e.start = barAt(from);
        e.end = barAt(to);
        e.confidence = 0.9;
        return e;
    };
    analyze::Result r;
    r.bpm = 120;
    r.downbeats = {barAt(0), barAt(1), barAt(2)};
    r.events = {event(analyze::EventKind::buildUp, 16, 32), event(analyze::EventKind::breakdown, 64, 80),
                event(analyze::EventKind::drop, 96, 112)};
    const auto cues = analyzecues::suggest(r, {}, context);
    ASSERT_EQ(cues.size(), 4u);
    std::set<juce::String> colours;
    for (const auto& cue : cues)
    {
        EXPECT_EQ(cue.colour, cueroles::colourText(cueroles::roleOfName(cue.name))) << cue.name;
        colours.insert(cue.colour);
    }
    EXPECT_EQ(colours.size(), 4u) << "INTRO, BUILD, BREAK and DROP: four colours";
    EXPECT_EQ(cues[0].colour, cueroles::colourText(cueroles::Role::intro));

    // The INTRO on the beat before the set's first sound is white too.
    context.firstSoundSeconds = barAt(3) + 0.3;
    const auto fromSound = analyzecues::suggest(r, {}, context);
    ASSERT_FALSE(fromSound.empty());
    EXPECT_EQ(fromSound[0].name, "INTRO");
    EXPECT_EQ(fromSound[0].colour, cueroles::colourText(cueroles::Role::intro));
}

TEST(ColourDifference, KnownValues)
{
    EXPECT_NEAR(colourdiff::contrastRatio(0xff000000, 0xffffffff), 21.0, 1e-6);
    EXPECT_NEAR(colourdiff::contrastRatio(0xff777777, 0xff777777), 1.0, 1e-9);
    EXPECT_NEAR(colourdiff::ciede2000(0xff000000, 0xffffffff), 100.0, 0.05);
    EXPECT_NEAR(colourdiff::ciede2000(0xff3366ff, 0xff3366ff), 0.0, 1e-9);
    EXPECT_NEAR(colourdiff::lab(0xffff0000).l, 53.24, 0.05);
}

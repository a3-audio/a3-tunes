// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "AnalyzeCues.h"

#include <gtest/gtest.h>

#include <cmath>
#include <optional>

namespace
{
// 120 bpm, first beat at 0.5 s, 4/4: bar n starts at 0.5 + 2 n seconds. 200 bars long.
analyzecues::Context context()
{
    analyzecues::Context c;
    c.grid.bpm = 120.0;
    c.grid.firstBeat = 0.5;
    c.lengthSeconds = 0.5 + 2.0 * 200;
    return c;
}

double barAt(int bar)
{
    return 0.5 + 2.0 * bar;
}

analyze::Event event(analyze::EventKind kind, int startBar, int endBar, double confidence = 0.9)
{
    analyze::Event e;
    e.kind = kind;
    e.startBar = startBar;
    e.endBar = endBar;
    e.start = barAt(startBar);
    e.end = barAt(endBar);
    e.confidence = confidence;
    return e;
}

analyze::Cue serverCue(double time, int bar, double confidence = 0.9)
{
    analyze::Cue c;
    c.time = time;
    c.bar = bar;
    c.confidence = confidence;
    return c;
}

a3t::Cue hot(int slot, double time, const juce::String& name = {})
{
    a3t::Cue c;
    c.kind = a3t::Cue::Kind::hot;
    c.slot = slot;
    c.time = time;
    c.name = name;
    return c;
}

analyze::Result analysis(std::vector<analyze::Event> events, std::vector<analyze::Cue> cues = {})
{
    analyze::Result r;
    r.bpm = 120;
    r.downbeats = {barAt(0), barAt(1), barAt(2)};
    r.events = std::move(events);
    r.cues = std::move(cues);
    return r;
}

std::vector<double> timesOf(const std::vector<a3t::Cue>& cues)
{
    std::vector<double> times;
    for (const auto& c : cues)
        times.push_back(c.time);
    return times;
}
} // namespace

TEST(AnalyzeCues, WithoutServerCuesTheIntroEachDropAndEachBreakdownBecomeCuesInTimeOrder)
{
    const auto r = analysis({event(analyze::EventKind::breakdown, 32, 48), event(analyze::EventKind::drop, 48, 64),
                             event(analyze::EventKind::drop, 96, 112)});
    const auto cues = analyzecues::suggest(r, {}, context());
    ASSERT_EQ(cues.size(), 4u);
    EXPECT_EQ(timesOf(cues), (std::vector<double>{barAt(0), barAt(32), barAt(48), barAt(96)}));
    EXPECT_EQ(cues[0].name, "INTRO");
    EXPECT_EQ(cues[1].name, "BREAK");
    EXPECT_EQ(cues[2].name, "DROP");
    EXPECT_EQ(cues[3].name, "DROP");
    for (int i = 0; i < (int)cues.size(); ++i)
    {
        EXPECT_EQ(cues[(size_t)i].kind, a3t::Cue::Kind::hot);
        EXPECT_EQ(cues[(size_t)i].slot, i) << "the free pads from A up, in time order";
    }
}

TEST(AnalyzeCues, ServerCuesAreTakenWhenThereAreAnyAndNamedAfterTheEventOnTheirBar)
{
    const auto r = analysis({event(analyze::EventKind::drop, 48, 64), event(analyze::EventKind::breakdown, 80, 96)},
                            {serverCue(barAt(16), 16), serverCue(barAt(48), 48), serverCue(barAt(80), 80)});
    const auto cues = analyzecues::suggest(r, {}, context());
    ASSERT_EQ(cues.size(), 3u) << "no INTRO and no event of its own beside the server's cues";
    EXPECT_EQ(timesOf(cues), (std::vector<double>{barAt(16), barAt(48), barAt(80)}));
    EXPECT_EQ(cues[0].name, "PHRASE");
    EXPECT_EQ(cues[1].name, "DROP");
    EXPECT_EQ(cues[2].name, "BREAK");
}

TEST(AnalyzeCues, ACueLandsOnTheSetsNearestBarLine)
{
    const auto r = analysis({}, {serverCue(barAt(10) + 0.6, 10), serverCue(barAt(30) - 0.7, 30)});
    const auto cues = analyzecues::suggest(r, {}, context());
    EXPECT_EQ(timesOf(cues), (std::vector<double>{barAt(10), barAt(30)}));
}

TEST(AnalyzeCues, ExistingCuesAreKeptAndOnlyTheFreePadsAreFilled)
{
    const auto r = analysis({event(analyze::EventKind::drop, 48, 64), event(analyze::EventKind::drop, 96, 112)});
    const std::vector<a3t::Cue> existing{hot(0, barAt(4), "MINE"), hot(2, barAt(70))};
    const auto cues = analyzecues::suggest(r, existing, context());
    ASSERT_EQ(cues.size(), 3u);
    EXPECT_EQ(timesOf(cues), (std::vector<double>{barAt(0), barAt(48), barAt(96)}));
    EXPECT_EQ(cues[0].slot, 1);
    EXPECT_EQ(cues[1].slot, 3);
    EXPECT_EQ(cues[2].slot, 4);
}

TEST(AnalyzeCues, NothingWithinFourBarsOfACueTheSetHolds)
{
    const auto r = analysis({event(analyze::EventKind::drop, 48, 64), event(analyze::EventKind::drop, 96, 112)});
    a3t::Cue memory = hot(-1, barAt(97));
    memory.kind = a3t::Cue::Kind::memory;
    const std::vector<a3t::Cue> existing{hot(5, barAt(2)), hot(6, barAt(51)), memory};
    const auto cues = analyzecues::suggest(r, existing, context());
    EXPECT_TRUE(cues.empty()) << "INTRO 2 bars, the first drop 3, the second 1 from a cue the set holds";
}

TEST(AnalyzeCues, TwoSuggestionsLieAtLeastEightBarsApart)
{
    const auto r = analysis({event(analyze::EventKind::breakdown, 40, 46), event(analyze::EventKind::drop, 46, 60, 0.95),
                             event(analyze::EventKind::buildUp, 52, 60)},
                            {});
    const auto cues = analyzecues::suggest(r, {}, context());
    EXPECT_EQ(timesOf(cues), (std::vector<double>{barAt(0), barAt(46)}))
        << "the drop wins over the breakdown 6 bars before it and the build-up 6 after";
}

TEST(AnalyzeCues, AtMostTheFreePadsPreferringDropsThenPhraseStartsThenBreaks)
{
    std::vector<analyze::Event> events;
    for (int i = 0; i < 6; ++i)
        events.push_back(event(analyze::EventKind::breakdown, 8 + 32 * i, 16 + 32 * i));
    for (int i = 0; i < 6; ++i)
        events.push_back(event(analyze::EventKind::drop, 24 + 32 * i, 32 + 32 * i, 0.6));
    std::sort(events.begin(), events.end(), [](const auto& a, const auto& b) { return a.start < b.start; });
    const std::vector<a3t::Cue> existing{hot(7, barAt(199))};
    const auto cues = analyzecues::suggest(analysis(events), existing, context());
    ASSERT_EQ(cues.size(), 7u) << "seven pads were free";
    int drops = 0, intros = 0;
    for (const auto& c : cues)
    {
        drops += c.name == "DROP" ? 1 : 0;
        intros += c.name == "INTRO" ? 1 : 0;
        EXPECT_LT(c.slot, 7);
    }
    EXPECT_EQ(drops, 6);
    EXPECT_EQ(intros, 1);
    for (size_t i = 1; i < cues.size(); ++i)
        EXPECT_LT(cues[i - 1].time, cues[i].time);
}

TEST(AnalyzeCues, AmongEqualKindsTheSurerOneWins)
{
    const auto r = analysis({}, {serverCue(barAt(20), 20, 0.6), serverCue(barAt(24), 24, 0.95)});
    std::vector<a3t::Cue> existing;
    for (int slot = 0; slot < 7; ++slot)
        existing.push_back(hot(slot, barAt(100 + 10 * slot)));
    const auto cues = analyzecues::suggest(r, existing, context());
    ASSERT_EQ(cues.size(), 1u);
    EXPECT_EQ(cues[0].time, barAt(24));
    EXPECT_EQ(cues[0].slot, 7);
}

TEST(AnalyzeCues, UnsureEventsAndServerCuesAreNotTaken)
{
    const auto r = analysis({event(analyze::EventKind::drop, 48, 64, 0.4)}, {serverCue(barAt(80), 80, 0.3)});
    const auto cues = analyzecues::suggest(r, {}, context());
    EXPECT_TRUE(cues.empty());
}

TEST(AnalyzeCues, NoneWithoutAGridOrPastTheTracksEnd)
{
    auto noGrid = context();
    noGrid.grid.bpm = 0;
    const auto r = analysis({event(analyze::EventKind::drop, 48, 64)});
    EXPECT_TRUE(analyzecues::suggest(r, {}, noGrid).empty());

    auto shortTrack = context();
    shortTrack.lengthSeconds = barAt(40);
    const auto cues = analyzecues::suggest(r, {}, shortTrack);
    EXPECT_EQ(timesOf(cues), (std::vector<double>{barAt(0)})) << "the drop lies after the end";
}

TEST(AnalyzeCues, NoPadFreeNoCue)
{
    std::vector<a3t::Cue> existing;
    for (int slot = 0; slot < analyzecues::pads; ++slot)
        existing.push_back(hot(slot, barAt(100 + 10 * slot)));
    const auto r = analysis({event(analyze::EventKind::drop, 48, 64)});
    EXPECT_TRUE(analyzecues::suggest(r, existing, context()).empty());
}

// The server's bar numbers count its downbeats, which are no regular bar grid: a cue goes by its time.
TEST(AnalyzeCues, IrregularServerBarsGiveTheSameCuesAsRegularOnes)
{
    const auto regular = analysis({event(analyze::EventKind::drop, 48, 64), event(analyze::EventKind::breakdown, 80, 96)},
                                  {serverCue(barAt(16), 16), serverCue(barAt(48), 48), serverCue(barAt(80), 80)});
    auto irregular = regular;
    irregular.events[0].startBar = 77;
    irregular.events[0].endBar = 101;
    irregular.events[1].startBar = 130;
    irregular.events[1].endBar = 151;
    irregular.cues[0].bar = 25;
    irregular.cues[1].bar = 77;
    irregular.cues[2].bar = 130;
    EXPECT_EQ(timesOf(analyzecues::suggest(irregular, {}, context())), timesOf(analyzecues::suggest(regular, {}, context())));
    EXPECT_EQ(timesOf(analyzecues::suggest(irregular, {}, context())), (std::vector<double>{barAt(16), barAt(48), barAt(80)}));
}

TEST(AnalyzeCues, AServerCueWhoseBarLineLiesBeforeTheTrackIsDropped)
{
    auto offset = context();
    offset.grid.firstBeat = 1.5; // the bar line nearest to 0.2 s lies at -0.5 s
    analyze::Result r;
    r.bpm = 120;
    r.cues = {serverCue(0.2, 0)};
    EXPECT_TRUE(analyzecues::suggest(r, {}, offset).empty());
}

// --- the first cue: on the beat before the first sound (2026-12-20) ---------------------------------------------

namespace
{
// beat n of context()'s grid in seconds
double beatAt(double beat)
{
    return 0.5 + 0.5 * beat;
}

// A waveform of `tracks` tracks at 150 columns a second, 20 s long, silent up to `soundFrom` seconds and loud from
// there on the last track; `whisperAt` puts one column below the audible peak on the first.
a3t::Waveform waveformWithSoundFrom(double soundFrom, int tracks = 3, std::optional<double> whisperAt = {})
{
    a3t::Waveform w;
    w.tracks = tracks;
    w.columnsPerSecond = 150;
    const int columns = 20 * 150;
    w.peaks.assign((size_t)(2 * tracks * columns), 0);
    const auto first = (int)std::ceil(soundFrom * w.columnsPerSecond);
    for (int c = first; c < columns; ++c)
    {
        const auto at = (size_t)(2 * ((tracks - 1) * columns + c));
        w.peaks[at] = -40;
        w.peaks[at + 1] = 40;
    }
    if (whisperAt)
        w.peaks[(size_t)(2 * (int)(*whisperAt * w.columnsPerSecond) + 1)] = analyzecues::audiblePeak - 1;
    return w;
}
} // namespace

TEST(AnalyzeCues, TheFirstSoundIsTheFirstColumnAnyTrackIsAudibleIn)
{
    const auto w = waveformWithSoundFrom(beatAt(3.7), 3, 0.4);
    const auto sound = analyzecues::firstSoundSeconds(w);
    ASSERT_TRUE(sound.has_value());
    EXPECT_NEAR(*sound, beatAt(3.7), 1.0 / 150) << "the whisper at 0.4 s is below the audible peak";
    EXPECT_GE(*sound, beatAt(3.7) - 1e-9);
    EXPECT_FALSE(analyzecues::firstSoundSeconds(waveformWithSoundFrom(99.0)).has_value()) << "silent throughout";
}

TEST(AnalyzeCues, TheFirstCueSitsOnTheBeatBeforeTheFirstSoundNotOnABarLine)
{
    // The set's first sound comes at beat 3.7: pad A goes to beat 3, which no bar line holds.
    auto c = context();
    c.firstSoundSeconds = analyzecues::firstSoundSeconds(waveformWithSoundFrom(beatAt(3.7)));
    const auto r = analysis({event(analyze::EventKind::drop, 48, 64)});
    const auto cues = analyzecues::suggest(r, {}, c);
    ASSERT_GE(cues.size(), 1u);
    EXPECT_DOUBLE_EQ(cues[0].time, beatAt(3));
    EXPECT_EQ(cues[0].slot, 0);
    EXPECT_EQ(cues[0].name, "INTRO");
    EXPECT_EQ(timesOf(cues), (std::vector<double>{beatAt(3), barAt(48)})) << "the first downbeat's INTRO at bar 0 is the same place";
}

TEST(AnalyzeCues, ASoundRightOnABeatGetsThatBeatAndNothingLiesInTheSilenceBeforeIt)
{
    // The first downbeat (bar 0) lies two bars before the sound: no cue in the silence.
    auto c = context();
    c.firstSoundSeconds = beatAt(8);
    const auto cues = analyzecues::suggest(analysis({}), {}, c);
    ASSERT_EQ(cues.size(), 1u);
    EXPECT_DOUBLE_EQ(cues[0].time, beatAt(8));
    EXPECT_EQ(cues[0].slot, 0);
}

TEST(AnalyzeCues, TheFirstCueComesBeforeEveryOtherKindAndBlocksOnlyItsOwnBar)
{
    // Every pad but one taken: the INTRO cue wins it over a drop. With pads free, a drop two bars after the start is
    // a cue of its own (the eight-bar spread is among the others), a phrase in the start's own bar is not.
    auto c = context();
    c.firstSoundSeconds = beatAt(5.2); // beat 5, in bar 1
    const auto r = analysis({event(analyze::EventKind::drop, 3, 16)}, {serverCue(barAt(1), 1), serverCue(barAt(3), 3)});
    std::vector<a3t::Cue> sevenTaken;
    for (int slot = 1; slot < analyzecues::pads; ++slot)
        sevenTaken.push_back(hot(slot, barAt(100 + 10 * slot)));
    const auto one = analyzecues::suggest(r, sevenTaken, c);
    ASSERT_EQ(one.size(), 1u);
    EXPECT_EQ(one[0].name, "INTRO");
    EXPECT_EQ(one[0].slot, 0);

    const auto all = analyzecues::suggest(r, {}, c);
    EXPECT_EQ(timesOf(all), (std::vector<double>{beatAt(5), barAt(3)}));
    ASSERT_EQ(all.size(), 2u);
    EXPECT_EQ(all[1].name, "DROP");
}

TEST(AnalyzeCues, NoFirstCueWithoutASoundOrBesideACueTheSetHolds)
{
    auto c = context();
    const auto r = analysis({event(analyze::EventKind::drop, 48, 64)});
    const auto before = analyzecues::suggest(r, {}, c);
    ASSERT_FALSE(before.empty());
    EXPECT_EQ(before[0].time, barAt(0)) << "no sound known: the first downbeat's INTRO, as before";
    c.firstSoundSeconds = beatAt(3.7);
    const auto cues = analyzecues::suggest(r, {hot(4, barAt(1), "MINE")}, c);
    EXPECT_EQ(timesOf(cues), (std::vector<double>{barAt(48)})) << "the DJ's cue a bar in is the start already";
}

TEST(AnalyzeCues, ASoundInTheFirstBeatBeforeTheGridStartsTheCueAtZero)
{
    auto c = context(); // the grid's beat -1 lies at 0.0 s, beat -2 before the track
    c.firstSoundSeconds = 0.1;
    const auto cues = analyzecues::suggest(analysis({}), {}, c);
    ASSERT_GE(cues.size(), 1u);
    EXPECT_DOUBLE_EQ(cues[0].time, 0.0);
    c.grid.firstBeat = 0.3; // beat -1 at -0.2 s
    const auto shifted = analyzecues::suggest(analysis({}), {}, c);
    ASSERT_GE(shifted.size(), 1u);
    EXPECT_DOUBLE_EQ(shifted[0].time, 0.0) << "never before the track";
}

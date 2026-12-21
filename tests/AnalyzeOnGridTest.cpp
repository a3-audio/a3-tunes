// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "AnalyzeOnGrid.h"

#include <gtest/gtest.h>

#include <cmath>

namespace
{
// 120 bpm, first beat at 0.5 s: bar n starts at 0.5 + 2 n seconds. 200 bars long.
BeatGrid grid()
{
    BeatGrid g;
    g.bpm = 120.0;
    g.firstBeat = 0.5;
    return g;
}

constexpr int beatsPerBar = 4;
constexpr double lengthBeats = 800;

double barAt(double bar)
{
    return 0.5 + 2.0 * bar;
}

analyze::Event event(analyze::EventKind kind, double start, double end, int startBar, int endBar)
{
    analyze::Event e;
    e.kind = kind;
    e.start = start;
    e.end = end;
    e.startBar = startBar;
    e.endBar = endBar;
    e.confidence = 0.9;
    return e;
}

analyze::Cue cue(double time, int bar)
{
    analyze::Cue c;
    c.time = time;
    c.bar = bar;
    c.confidence = 0.9;
    return c;
}

analyze::Result onGrid(const analyze::Result& r, const BeatGrid& g = grid(), double length = lengthBeats)
{
    return analyze::onSetGrid(r, g, beatsPerBar, length);
}
} // namespace

TEST(AnalyzeOnGrid, BarsComeFromTheTimesOnTheSetsGridNotFromTheServer)
{
    analyze::Result regular, irregular;
    regular.events = {event(analyze::EventKind::buildUp, barAt(32), barAt(40), 32, 40),
                      event(analyze::EventKind::drop, barAt(40), barAt(48), 40, 48)};
    regular.cues = {cue(barAt(40), 40)};
    irregular = regular;
    irregular.events[0].startBar = 51; // a server whose "bars" hold one to three beats counts more of them
    irregular.events[0].endBar = 66;
    irregular.events[1].startBar = 66;
    irregular.events[1].endBar = 79;
    irregular.cues[0].bar = 66;

    const auto fromRegular = onGrid(regular);
    EXPECT_EQ(onGrid(irregular), fromRegular);
    ASSERT_EQ(fromRegular.events.size(), 2u);
    EXPECT_EQ(fromRegular.events[0].startBar, 32);
    EXPECT_EQ(fromRegular.events[0].endBar, 40);
    EXPECT_EQ(fromRegular.events[1].startBar, 40);
    EXPECT_EQ(fromRegular.events[1].endBar, 48);
    ASSERT_EQ(fromRegular.cues.size(), 1u);
    EXPECT_EQ(fromRegular.cues[0].bar, 40);
}

TEST(AnalyzeOnGrid, TimesNearABarLineTakeTheNearestOne)
{
    analyze::Result r;
    r.events = {event(analyze::EventKind::drop, barAt(9.9), barAt(18.1), 0, 0)};
    r.cues = {cue(barAt(20.2), 0)};
    const auto on = onGrid(r);
    ASSERT_EQ(on.events.size(), 1u);
    EXPECT_EQ(on.events[0].startBar, 10);
    EXPECT_EQ(on.events[0].endBar, 18);
    ASSERT_EQ(on.cues.size(), 1u);
    EXPECT_EQ(on.cues[0].bar, 20);
}

// The first real run (Ellen Allien - Love Distortion, Introversion Remix): the set's grid is 133 bpm from
// 0.016 s; the server called its breakdown 1:55.5 to 2:28.0 bars 108 to 133, 25 "bars" for 18 real ones.
TEST(AnalyzeOnGrid, TheFirstRealBreakdownIsEighteenBarsNotTwentyFive)
{
    BeatGrid ellen;
    ellen.bpm = 133.0;
    ellen.firstBeat = 0.016;
    analyze::Result r;
    r.events = {event(analyze::EventKind::breakdown, 115.5, 148.0, 108, 133)};
    r.cues = {cue(115.5, 108)};
    const auto on = onGrid(r, ellen, ellen.beatsAt(6 * 60.0));
    ASSERT_EQ(on.events.size(), 1u);
    EXPECT_EQ(on.events[0].startBar, 64);
    EXPECT_EQ(on.events[0].endBar, 82);
    EXPECT_EQ(on.events[0].endBar - on.events[0].startBar, 18);
    ASSERT_EQ(on.cues.size(), 1u);
    EXPECT_EQ(on.cues[0].bar, 64);
}

TEST(AnalyzeOnGrid, WhatLiesOutsideTheTrackIsDropped)
{
    analyze::Result r;
    r.events = {event(analyze::EventKind::drop, barAt(10), barAt(18), 10, 18),
                event(analyze::EventKind::drop, barAt(200), barAt(204), 300, 304),  // the track ends at bar 200
                event(analyze::EventKind::roll, barAt(250), barAt(251), 350, 351)};
    r.cues = {cue(barAt(10), 10), cue(barAt(200), 300), cue(barAt(260), 360)};
    const auto on = onGrid(r);
    ASSERT_EQ(on.events.size(), 1u);
    EXPECT_EQ(on.events[0].startBar, 10);
    ASSERT_EQ(on.cues.size(), 1u);
    EXPECT_EQ(on.cues[0].bar, 10);

    // The grid runs on backwards before its first beat: a bar line there is in the track while its time is.
    BeatGrid late = grid();
    late.firstBeat = 10.0;
    analyze::Result intro;
    intro.cues = {cue(0.2, 0)};
    const auto kept = onGrid(intro, late);
    ASSERT_EQ(kept.cues.size(), 1u);
    EXPECT_EQ(kept.cues[0].bar, -5) << "bar -5 lies at 0.0 s";

    BeatGrid offset = grid();
    offset.firstBeat = 1.5; // the bar line nearest to 0.2 s lies at -0.5 s, before the track
    analyze::Result early;
    early.events = {event(analyze::EventKind::breakdown, 0.2, 9.0, 0, 4)};
    early.cues = {cue(0.2, 0)};
    const auto none = onGrid(early, offset);
    EXPECT_TRUE(none.events.empty());
    EXPECT_TRUE(none.cues.empty());
}

TEST(AnalyzeOnGrid, AnEventThatRunsPastTheEndEndsOnTheLastBarLine)
{
    analyze::Result r;
    r.events = {event(analyze::EventKind::breakdown, barAt(196), barAt(210), 196, 210)};
    const auto on = onGrid(r);
    ASSERT_EQ(on.events.size(), 1u);
    EXPECT_EQ(on.events[0].endBar, 200);
}

TEST(AnalyzeOnGrid, WithoutAGridNothingIsLeft)
{
    analyze::Result r;
    r.events = {event(analyze::EventKind::drop, barAt(10), barAt(18), 10, 18)};
    r.cues = {cue(barAt(10), 10)};
    const auto on = onGrid(r, BeatGrid{});
    EXPECT_TRUE(on.events.empty());
    EXPECT_TRUE(on.cues.empty());
}

// ---- the set's grid from the server's beats (the one upload's stage 1) ----------------------------------

namespace
{
analyze::Result beatsAt(double bpm, double first, int count, double downbeatOffsetBeats, double jitter = 0.0)
{
    analyze::Result r;
    r.bpm = bpm;
    const auto period = 60.0 / bpm;
    for (int i = 0; i < count; ++i)
        r.beats.push_back(first + i * period + (i % 2 == 0 ? jitter : -jitter));
    for (int i = (int) downbeatOffsetBeats; i < count; i += 4)
        r.downbeats.push_back(r.beats[(size_t) i]);
    return r;
}
} // namespace

TEST(SetGridFromAnalysis, ExactBeatsGiveTheirTempoAndTheFirstDownbeatMovedToTheStartByWholeBars)
{
    const auto grid = analyze::setGridFrom(beatsAt(128.0, 0.12, 64, 4));
    ASSERT_TRUE(grid.has_value());
    EXPECT_NEAR(grid->bpm, 128.0, 1e-9);
    EXPECT_NEAR(grid->firstBeat, 0.12, 1e-9) << "the downbeat at 1.995 s is a bar after 0.12 s";
}

TEST(SetGridFromAnalysis, TheTempoIsFittedThroughAllBeatsNotTakenFromTheRoundedMedian)
{
    // The server's bpm is the median interval of beats on a frame grid; the line through every beat is finer.
    auto r = beatsAt(127.93, 0.3, 960, 1, 0.01);
    r.bpm = 128.0;
    const auto grid = analyze::setGridFrom(r);
    ASSERT_TRUE(grid.has_value());
    EXPECT_NEAR(grid->bpm, 127.93, 0.001);
    const auto downbeat = r.downbeats.front();
    const auto bar = 4 * 60.0 / grid->bpm;
    const auto phase = std::fmod(downbeat - grid->firstBeat + bar * 100, bar);
    EXPECT_LT(std::min(phase, bar - phase), 0.011) << "a bar line lies on the first downbeat, within the beats' own 10 ms jitter";
}

TEST(SetGridFromAnalysis, WithoutDownbeatsTheFirstBeatIsTheOne)
{
    auto r = beatsAt(120.0, 0.25, 16, 0);
    r.downbeats.clear();
    const auto grid = analyze::setGridFrom(r);
    ASSERT_TRUE(grid.has_value());
    EXPECT_NEAR(grid->firstBeat, 0.25, 1e-9);
}

TEST(SetGridFromAnalysis, FewerThanTwoBeatsGiveNoGrid)
{
    EXPECT_FALSE(analyze::setGridFrom(beatsAt(120.0, 0.25, 1, 0)).has_value());
    EXPECT_FALSE(analyze::setGridFrom(analyze::Result{}).has_value());
}

namespace
{
// Server beats on the grid's own beats (0.5 + 0.5 i s), with curves whose stems come in the order vocals, music, drums,
// bass; a stem's centroid on beat i is 1000 * (its slot in the set + 1) + i.
analyze::Result withCurves(int beats)
{
    analyze::Result r;
    r.bpm = 120;
    for (int i = 0; i < beats; ++i)
        r.beats.push_back(0.5 + 0.5 * i);
    juce::Array<juce::var> stems;
    const std::pair<const char*, int> roles[] = {{"vocals", 3}, {"music", 2}, {"drums", 1}, {"bass", 0}};
    for (const auto& [role, slot] : roles)
    {
        juce::Array<juce::var> level, onsets, centroid, flatness;
        for (int i = 0; i < beats; ++i)
        {
            level.add(-12.0);
            onsets.add(1);
            centroid.add(1000.0 * (slot + 1) + i);
            flatness.add(0.1);
        }
        auto* stem = new juce::DynamicObject();
        stem->setProperty("name", role);
        stem->setProperty("role", role);
        stem->setProperty("level_db", level);
        stem->setProperty("onsets", onsets);
        stem->setProperty("centroid_hz", centroid);
        stem->setProperty("flatness", flatness);
        stem->setProperty("pitch_hz", juce::var());
        stems.add(juce::var(stem));
    }
    auto* curves = new juce::DynamicObject();
    curves->setProperty("beat_count", beats);
    curves->setProperty("stems", stems);
    r.curves = juce::var(curves);
    return r;
}
} // namespace

TEST(CentroidsOnSetGrid, EachSetBeatTakesTheServerBeatItsMiddleFallsInAndEachStemItsRolesSlot)
{
    const auto centroids = analyze::centroidsOnSetGrid(withCurves(8), grid(), 8);
    for (int slot = 0; slot < 4; ++slot)
    {
        ASSERT_EQ(centroids[(size_t)slot].size(), 8u) << slot;
        for (int beat = 0; beat < 8; ++beat)
            EXPECT_EQ(centroids[(size_t)slot][(size_t)beat], 1000.0 * (slot + 1) + beat) << slot << " " << beat;
    }
}

TEST(CentroidsOnSetGrid, ASetBeatOutsideTheServersBeatsHasNone)
{
    // The server's last beat is closed by the median spacing; set beats past it (or before its first) read 0.
    auto r = withCurves(4);
    const auto centroids = analyze::centroidsOnSetGrid(r, grid(), 6);
    EXPECT_EQ(centroids[2][3], 3003.0);
    EXPECT_EQ(centroids[2][4], 0.0);
    EXPECT_EQ(centroids[2][5], 0.0);
}

TEST(CentroidsOnSetGrid, WithoutOrWithBrokenCurvesThereAreNone)
{
    auto r = withCurves(8);
    r.curves = juce::var();
    for (const auto& stem : analyze::centroidsOnSetGrid(r, grid(), 8))
        EXPECT_TRUE(stem.empty());
    auto broken = withCurves(8);
    broken.curves.getDynamicObject()->setProperty("beat_count", 9);   // not the number of beats
    for (const auto& stem : analyze::centroidsOnSetGrid(broken, grid(), 8))
        EXPECT_TRUE(stem.empty());
}

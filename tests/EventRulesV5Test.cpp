// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "EventRulesV5.h"

#include "A3tAdapter.h"
#include "EventRules/Directions.h"
#include "EventRules/RuleConstants.h"
#include "EventRules/StemRoles.h"
#include "MotionLite.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <functional>

namespace
{
// 120 bpm, first beat at 0.5 s: bar n starts at 0.5 + 2 n seconds, beat 4 n.
rulesv5::Context context()
{
    rulesv5::Context c;
    c.grid.bpm = 120.0;
    c.grid.firstBeat = 0.5;
    c.lengthBeats = 400;
    c.seedName = "Song - 1 - low";
    return c;
}

analyze::Event event(analyze::EventKind kind, int startBar, int endBar, double confidence = 0.9)
{
    analyze::Event e;
    e.kind = kind;
    e.startBar = startBar;
    e.endBar = endBar;
    e.start = 0.5 + 2.0 * startBar;
    e.end = 0.5 + 2.0 * endBar;
    e.confidence = confidence;
    return e;
}

analyze::Result analysisWith(std::vector<analyze::Event> events)
{
    analyze::Result r;
    r.bpm = 120;
    r.events = std::move(events);
    return r;
}

a3t::Event prepared(int stem, double beat, a3t::Shape shape = a3t::Shape::orbit, double bars = 4)
{
    a3t::Event e;
    e.origin = a3t::Origin::prepared;
    e.stem = stem;
    e.beat = beat;
    e.shape = shape;
    e.bars = bars;
    e.seed = 7;
    return e;
}

const a3t::Event* findAt(const std::vector<a3t::Event>& events, int stem, double beat)
{
    for (const auto& e : events)
        if (e.stem == stem && e.beat == beat)
            return &e;
    return nullptr;
}

// The shot of `stem` on `beat`, not a position on it (round 3: a sweep's position rests where a drop's entry starts).
const a3t::Event* shotAt(const std::vector<a3t::Event>& events, int stem, double beat)
{
    for (const auto& e : events)
        if (e.stem == stem && e.beat == beat && e.type == a3t::EventType::shot)
            return &e;
    return nullptr;
}
} // namespace

TEST(RulesV5, WithoutEventsTheShotsAreV4s)
{
    const std::vector<a3t::Event> v4{prepared(1, 16), prepared(3, 32)};
    EXPECT_EQ(rulesv5::apply(v4, analysisWith({}), context()), v4);
}

TEST(RulesV5, ABuildUpRisesTheMusicFromItsFirstDownbeat)
{
    const auto out = rulesv5::apply({}, analysisWith({event(analyze::EventKind::buildUp, 32, 40)}), context());
    ASSERT_EQ(out.size(), 1u);
    EXPECT_EQ(out[0].stem, 2);
    EXPECT_EQ(out[0].beat, 128.0);
    EXPECT_EQ(out[0].shape, a3t::Shape::rise);
    EXPECT_EQ(out[0].bars, 8.0);
    EXPECT_EQ(out[0].speed, a3t::defaultRate(a3t::Shape::rise)) << "RISE ignores it";
    EXPECT_EQ(out[0].origin, a3t::Origin::prepared);
    EXPECT_NE(out[0].seed, 0u);
}

TEST(RulesV5, ALongBuildUpRisesForEightBarsAtMost)
{
    const auto out = rulesv5::apply({}, analysisWith({event(analyze::EventKind::buildUp, 16, 40)}), context());
    ASSERT_EQ(out.size(), 1u);
    EXPECT_EQ(out[0].bars, 8.0);
}

TEST(RulesV5, ARollScattersTheTopsInEighths)
{
    // The tops hold no surface and no melody: they never ORBIT (a3-analysis StemRoles.h). A roll is a fill: SCAT.
    const auto out = rulesv5::apply({}, analysisWith({event(analyze::EventKind::roll, 38, 40)}), context());
    ASSERT_EQ(out.size(), 1u);
    EXPECT_EQ(out[0].stem, 1);
    EXPECT_EQ(out[0].beat, 152.0);
    EXPECT_EQ(out[0].shape, a3t::Shape::scat);
    EXPECT_EQ(out[0].speed, a3t::NoteValue::eighth) << "twice the hop of a beat, as v4's roll steps up";
    EXPECT_EQ(out[0].bars, 2.0);
}

// Round 2 (2026-12-21): "a drop must always enter with a cool movement" -- on the music, never on the drums.
TEST(RulesV5, EveryDropEntersOnTheMusicCrossThenScatByTurns)
{
    const auto out = rulesv5::apply({}, analysisWith({event(analyze::EventKind::drop, 40, 48), event(analyze::EventKind::drop, 60, 68),
                                                      event(analyze::EventKind::drop, 80, 88)}),
                                    context());
    ASSERT_EQ(out.size(), 3u);
    for (const auto& e : out)
    {
        EXPECT_EQ(e.stem, 2) << "never on the drums: the kick stays put";
        EXPECT_EQ(e.bars, 1.0);
    }
    EXPECT_EQ(out[0].shape, a3t::Shape::ping);
    EXPECT_EQ(out[0].beat, 160.0);
    EXPECT_EQ(out[1].shape, a3t::Shape::scat);
    EXPECT_EQ(out[2].shape, a3t::Shape::ping);
}

TEST(RulesV5, ABreakdownSinksTheBassAndLeavesTheRest)
{
    // The drums (tops) never RISE: they hold still; the bass sinks.
    const auto out = rulesv5::apply({}, analysisWith({event(analyze::EventKind::breakdown, 2, 10)}), context());
    ASSERT_EQ(out.size(), 1u);
    for (const int stem : {0})
    {
        const auto* sink = findAt(out, stem, 8.0);
        ASSERT_NE(sink, nullptr) << stem;
        EXPECT_EQ(sink->shape, a3t::Shape::rise); // RISE: the azimuth holds
        EXPECT_EQ(sink->bars, 8.0);
        EXPECT_EQ(sink->speed, a3t::defaultRate(a3t::Shape::rise)); // RISE ignores it
        EXPECT_EQ(sink->elevBase, std::optional<double>(15.0));
        EXPECT_EQ(sink->elevDepth, std::optional<double>(15.0));
        EXPECT_TRUE(sink->elevInvert);
        EXPECT_EQ(sink->elevRate, std::nullopt) << "SHOT: one wave across the breakdown";
    }
}

TEST(RulesV5, ABreakdownGivesWayToAShotAlreadyThere)
{
    const std::vector<a3t::Event> v4{prepared(1, 16)};
    const auto out = rulesv5::apply(v4, analysisWith({event(analyze::EventKind::breakdown, 2, 10)}), context());
    ASSERT_EQ(out.size(), 2u);
    EXPECT_EQ(*findAt(out, 1, 16), v4[0]);
    EXPECT_NE(findAt(out, 0, 8.0), nullptr);
}

TEST(RulesV5, ALongBreakdownSinksForEightBarsAtMost)
{
    const auto out = rulesv5::apply({}, analysisWith({event(analyze::EventKind::breakdown, 2, 30)}), context());
    ASSERT_EQ(out.size(), 1u);
    EXPECT_EQ(out[0].bars, 8.0);
}

TEST(RulesV5, ADropsEntrySwellsOnTheMusicTheDrumsNever)
{
    // The drop's entry CROSS (1 bar) swells once, shallower; a prepared tops CROSS in the drop keeps its height: the drop
    // swell is on a stem without the kick (round 1's decision).
    const std::vector<a3t::Event> v4{prepared(1, 168, a3t::Shape::ping, 4), prepared(1, 200, a3t::Shape::ping, 1)};
    const auto out = rulesv5::apply(v4, analysisWith({event(analyze::EventKind::drop, 40, 48)}), context());
    const auto* own = findAt(out, 2, 160);
    ASSERT_NE(own, nullptr);
    EXPECT_EQ(own->elevDepth, std::optional<double>(15.0));
    EXPECT_FALSE(own->elevBase.has_value());
    EXPECT_FALSE(own->elevInvert);
    EXPECT_EQ(own->elevRate, std::nullopt) << "SHOT: one wave across its bar";
    EXPECT_FALSE(findAt(out, 1, 168)->elevDepth.has_value());
    EXPECT_FALSE(findAt(out, 1, 200)->elevDepth.has_value());
}

TEST(RulesV5, ADropsScatterKeepsItsOwnHeight)
{
    const auto out = rulesv5::apply({}, analysisWith({event(analyze::EventKind::drop, 40, 48), event(analyze::EventKind::drop, 60, 68)}),
                                    context());
    ASSERT_EQ(out.size(), 2u);
    EXPECT_EQ(out[1].stem, 2);
    EXPECT_EQ(out[1].shape, a3t::Shape::scat);
    EXPECT_FALSE(out[1].elevDepth.has_value());
}

TEST(RulesV5, ARollLiftsTheTopsUpToItsEnd)
{
    const auto out = rulesv5::apply({}, analysisWith({event(analyze::EventKind::roll, 38, 40)}), context());
    ASSERT_EQ(out.size(), 1u);
    EXPECT_FALSE(out[0].elevBase.has_value());
    EXPECT_EQ(out[0].elevDepth, std::optional<double>(30.0));
    // Half a wave across the 2-bar roll: a wave every 4 bars, up at the roll's end.
    EXPECT_EQ(out[0].elevRate, std::optional{a3t::NoteValue::fourBars});
    EXPECT_DOUBLE_EQ(a3t::lengthInBeats(*out[0].elevRate), 2.0 * out[0].bars * 4.0);
    EXPECT_FALSE(out[0].elevInvert);
}

TEST(RulesV5, ABuildUpRisesHigherThanTheOwnRise)
{
    const auto out = rulesv5::apply({}, analysisWith({event(analyze::EventKind::buildUp, 32, 40)}), context());
    ASSERT_EQ(out.size(), 1u);
    EXPECT_FALSE(out[0].elevBase.has_value());
    EXPECT_EQ(out[0].elevDepth, std::optional<double>(80.0));
    EXPECT_EQ(out[0].elevRate, std::nullopt) << "SHOT: once across the build-up";
}

TEST(RulesV5, NoHeightBelowTheHorizonOrAboveTheZenith)
{
    const std::vector<a3t::Event> v4{prepared(1, 168, a3t::Shape::ping, 4), prepared(1, 100, a3t::Shape::ping, 0.5),
                                     prepared(2, 300, a3t::Shape::orbit, 8)};
    const auto out = rulesv5::apply(v4,
                                    analysisWith({event(analyze::EventKind::breakdown, 2, 10), event(analyze::EventKind::buildUp, 16, 24),
                                                  event(analyze::EventKind::drop, 24, 32), event(analyze::EventKind::roll, 36, 40),
                                                  event(analyze::EventKind::drop, 40, 48), event(analyze::EventKind::breakdown, 50, 66),
                                                  event(analyze::EventKind::drop, 66, 82)}),
                                    context());
    int waves = 0;
    for (const auto& e : out)
    {
        if (!e.elevDepth)
            continue;
        ++waves;
        EXPECT_GE(*e.elevDepth, 0.0);
        EXPECT_GE(e.elevBase.value_or(0.0), 0.0);
        EXPECT_LE(e.elevBase.value_or(0.0) + *e.elevDepth, 90.0);
        if (e.elevInvert)
        {
            ASSERT_TRUE(e.elevBase.has_value());
            EXPECT_GE(*e.elevBase - *e.elevDepth, 0.0);
        }
        // The RATE pot's: SHOT, or a wave no longer than its longest note value.
        if (e.elevRate)
            EXPECT_LE(a3t::lengthInBeats(*e.elevRate), a3t::lengthInBeats(a3t::NoteValue::eightBars));
    }
    EXPECT_GE(waves, 6);
}

TEST(RulesV5, HeightsAreTheSameEveryRun)
{
    const auto analysis = analysisWith({event(analyze::EventKind::breakdown, 2, 10), event(analyze::EventKind::buildUp, 16, 24),
                                        event(analyze::EventKind::roll, 22, 24), event(analyze::EventKind::drop, 24, 32)});
    const std::vector<a3t::Event> v4{prepared(1, 100, a3t::Shape::ping, 1)};
    EXPECT_EQ(rulesv5::apply(v4, analysis, context()), rulesv5::apply(v4, analysis, context()));
}

TEST(RulesV5, NoSinkNearAHandShot)
{
    auto c = context();
    c.handSlots = {{0, 9.0}};
    EXPECT_TRUE(rulesv5::apply({}, analysisWith({event(analyze::EventKind::breakdown, 2, 10)}), c).empty());
}

TEST(RulesV5, AnEventBelowHalfConfidenceIsIgnored)
{
    EXPECT_TRUE(rulesv5::apply({}, analysisWith({event(analyze::EventKind::drop, 40, 48, 0.49)}), context()).empty());
    EXPECT_EQ(rulesv5::apply({}, analysisWith({event(analyze::EventKind::drop, 40, 48, 0.5)}), context()).size(), 1u);
}

TEST(RulesV5, APreparedShotInTheWayGivesWayOthersStay)
{
    // A v4 orbit on the music from beat 156 (4 bars) meets the drop's entry CROSS at 160; the vocals' one stays.
    const std::vector<a3t::Event> v4{prepared(2, 156), prepared(3, 160), prepared(2, 200)};
    const auto out = rulesv5::apply(v4, analysisWith({event(analyze::EventKind::drop, 40, 48)}), context());
    EXPECT_EQ(findAt(out, 2, 156), nullptr);
    ASSERT_NE(findAt(out, 2, 160), nullptr);
    EXPECT_EQ(findAt(out, 2, 160)->shape, a3t::Shape::ping);
    EXPECT_NE(findAt(out, 3, 160), nullptr);
    EXPECT_NE(findAt(out, 2, 200), nullptr);
}

TEST(RulesV5, NothingLandsNearAHandShot)
{
    auto c = context();
    c.handSlots = {{2, 161.0}};
    EXPECT_TRUE(rulesv5::apply({}, analysisWith({event(analyze::EventKind::drop, 40, 48)}), c).empty());
}

TEST(RulesV5, TheStartLandsOnTheSetsOwnBarLine)
{
    // The analysis puts the drop 0.3 s late: the shot still starts on the grid's bar line.
    auto e = event(analyze::EventKind::drop, 40, 48);
    e.start += 0.3;
    const auto out = rulesv5::apply({}, analysisWith({e}), context());
    ASSERT_EQ(out.size(), 1u);
    EXPECT_EQ(out[0].beat, 160.0);
}

TEST(RulesV5, NothingStartsPastTheEndOrWithoutAGrid)
{
    auto c = context();
    c.lengthBeats = 100;
    EXPECT_TRUE(rulesv5::apply({}, analysisWith({event(analyze::EventKind::drop, 40, 48)}), c).empty());
    c = context();
    c.grid.bpm = 0;
    EXPECT_TRUE(rulesv5::apply({}, analysisWith({event(analyze::EventKind::drop, 40, 48)}), c).empty());
}

TEST(RulesV5, TheSameInputGivesTheSameSeeds)
{
    const auto a = rulesv5::apply({}, analysisWith({event(analyze::EventKind::roll, 38, 40)}), context());
    const auto b = rulesv5::apply({}, analysisWith({event(analyze::EventKind::roll, 38, 40)}), context());
    EXPECT_EQ(a, b);
}

// The server's bar numbers count its downbeats, and many of its "bars" hold one to three beats: only the
// times are musical. The length of a shot comes from them on the set's grid.
TEST(RulesV5, AnEventsLengthComesFromItsTimesNotFromTheServersBars)
{
    auto rollOverIrregularBars = event(analyze::EventKind::roll, 38, 40);
    rollOverIrregularBars.startBar = 61;
    rollOverIrregularBars.endBar = 68; // 7 server "bars" for 2 real ones
    auto out = rulesv5::apply({}, analysisWith({rollOverIrregularBars}), context());
    ASSERT_EQ(out.size(), 1u);
    EXPECT_EQ(out[0].bars, 2.0);

    auto shortLookingBuildUp = event(analyze::EventKind::buildUp, 32, 38);
    shortLookingBuildUp.endBar = shortLookingBuildUp.startBar + 1; // 1 server "bar" for 6 real ones
    out = rulesv5::apply({}, analysisWith({shortLookingBuildUp}), context());
    ASSERT_EQ(out.size(), 1u);
    EXPECT_EQ(out[0].bars, 6.0);
}

TEST(RulesV5, IrregularServerBarsGiveTheSameShotsAsRegularOnes)
{
    const std::vector<analyze::Event> regular{event(analyze::EventKind::buildUp, 32, 38), event(analyze::EventKind::roll, 38, 40),
                                              event(analyze::EventKind::drop, 40, 48), event(analyze::EventKind::drop, 64, 72)};
    auto irregular = regular;
    int counted = 0;
    for (auto& e : irregular)
    {
        e.startBar = (counted += 3);
        e.endBar = (counted += 5);
    }
    const std::vector<a3t::Event> v4{prepared(1, 16), prepared(3, 32)};
    EXPECT_EQ(rulesv5::apply(v4, analysisWith(irregular), context()), rulesv5::apply(v4, analysisWith(regular), context()));
}

namespace
{
// 120 bars of four stems, every beat loud; `silent` names (stem, beat) pairs that are not.
eventrules::Bars loudBars(std::initializer_list<std::pair<int, int>> silent = {})
{
    eventrules::Bars bars;
    for (int s = 0; s < eventrules::Bars::stems; ++s)
    {
        bars.level[(size_t)s].assign(120, -15.0);
        bars.bright[(size_t)s].assign(120, -35.0);
        bars.beatLevel[(size_t)s].assign(480, -15.0);
    }
    bars.flux.assign(120, 1.0);
    for (const auto& [stem, beat] : silent)
        bars.beatLevel[(size_t)stem][(size_t)beat] = -90.0;
    return bars;
}

analyze::Result everyKind()
{
    return analysisWith({event(analyze::EventKind::breakdown, 2, 10), event(analyze::EventKind::buildUp, 16, 24),
                         event(analyze::EventKind::drop, 24, 32), event(analyze::EventKind::roll, 36, 40),
                         event(analyze::EventKind::drop, 40, 48), event(analyze::EventKind::breakdown, 50, 66)});
}
} // namespace

TEST(RulesV5, TheTopsNeverOrbitNorRise)
{
    const auto out = rulesv5::apply({}, everyKind(), context());
    int tops = 0;
    for (const auto& e : out)
        if (e.stem == 1)
        {
            ++tops;
            EXPECT_TRUE(e.shape == a3t::Shape::ping || e.shape == a3t::Shape::scat) << "beat " << e.beat;
        }
    EXPECT_GE(tops, 1);
}

TEST(RulesV5, NothingLandsWhereItsStemIsSilent)
{
    // The music is silent where the build-up starts (beat 64) and where the first drop lands (beat 96), the bass where
    // the first breakdown starts (beat 8): none of those three is placed; the roll, the second drop and the second
    // breakdown are.
    const auto bars = loudBars({{2, 64}, {2, 96}, {0, 8}});
    auto c = context();
    c.bars = &bars;
    const auto out = rulesv5::apply({}, everyKind(), c);
    EXPECT_EQ(findAt(out, 2, 64), nullptr);
    EXPECT_EQ(findAt(out, 2, 96), nullptr);
    EXPECT_EQ(findAt(out, 0, 8), nullptr);
    EXPECT_NE(findAt(out, 2, 160), nullptr) << "the second drop's music sounds";
    EXPECT_NE(findAt(out, 1, 144), nullptr) << "the roll's tops sound";
    EXPECT_NE(findAt(out, 0, 200), nullptr) << "the second breakdown's bass sounds";
    for (const auto& e : out)
        EXPECT_FALSE(eventrules::silentOn(bars, e.stem, e.beat)) << e.stem << " " << e.beat;
}

TEST(RulesV5, ASilentEventsShotTakesNothingsPlace)
{
    // The drop's entry would land where the music is silent: it is not placed, and the prepared music shot it would
    // have replaced stays.
    auto bars = loudBars({{2, 160}});
    auto c = context();
    c.bars = &bars;
    const std::vector<a3t::Event> v4{prepared(2, 158, a3t::Shape::ping, 1)};
    const auto out = rulesv5::apply(v4, analysisWith({event(analyze::EventKind::drop, 40, 48)}), c);
    ASSERT_EQ(out.size(), 1u);
    EXPECT_EQ(out[0].beat, 158.0);
}

// --- steps 3 and 4 (2026-12-21): the drums move only where they deviate, the melodic stems in phrases --------------

namespace
{
// 120 bars; the tops play 8ths (a groove), every stem loud on every beat; the music and vocals rest where `rests` says.
eventrules::Bars grooveBars()
{
    auto bars = loudBars();
    for (int s = 0; s < eventrules::Bars::stems; ++s)
        bars.onsetsPerBeat[(size_t)s].assign(480, 1.0);
    bars.onsetsPerBeat[1].assign(480, 2.0);
    return bars;
}

void topsAttacksIn(eventrules::Bars& bars, int fromBar, int toBar, double attacks)
{
    for (int beat = fromBar * 4; beat < toBar * 4; ++beat)
        bars.onsetsPerBeat[1][(size_t)beat] = attacks;
}

void quietIn(eventrules::Bars& bars, int stem, int fromBeat, int toBeat)
{
    for (int beat = fromBeat; beat < toBeat; ++beat)
        bars.beatLevel[(size_t)stem][(size_t)beat] = -90.0;
}

std::vector<a3t::Event> onStem(const std::vector<a3t::Event>& events, int stem)
{
    std::vector<a3t::Event> result;
    for (const auto& e : events)
        if (e.stem == stem)
            result.push_back(e);
    return result;
}

double hitAt(const a3t::Event& e, double t)
{
    const auto shape = a3tadapter::shapeOf(e.shape);
    return motionlite::shapePose(shape, spatial::Pose{0.0f, 0.0f, 60.0f}, t, e.bars * 4.0, e.seed, e.reversed, e.speed).azimuth;
}

double apart(double a, double b)
{
    return std::abs(std::remainder(a - b, 360.0));
}
} // namespace

TEST(RulesV5, TheDrumsHoldStillInTheGroove)
{
    // Kick and backbeat snare share the drums stem: a drop in a steady groove moves nothing there, nor does a prepared
    // tops CROSS; the music's shot stays, and the drop enters on the music.
    const auto bars = grooveBars();
    auto c = context();
    c.bars = &bars;
    const std::vector<a3t::Event> v4{prepared(1, 200, a3t::Shape::ping, 1), prepared(2, 300, a3t::Shape::orbit, 2)};
    const auto out = rulesv5::apply(v4, analysisWith({event(analyze::EventKind::drop, 40, 48)}), c);
    EXPECT_TRUE(onStem(out, 1).empty());
    EXPECT_NE(findAt(out, 2, 160), nullptr) << "the drop's entry on the music";
}

TEST(RulesV5, AFillMovesTheDrumsAtItsHitsNoteValueForTheFillOnly)
{
    auto bars = grooveBars();
    topsAttacksIn(bars, 30, 31, 4.0); // a bar of 16ths after eight bars of 8ths
    auto c = context();
    c.bars = &bars;
    const auto out = rulesv5::apply({prepared(1, 120, a3t::Shape::scat, 4)}, analysisWith({}), c);
    const auto tops = onStem(out, 1);
    ASSERT_EQ(tops.size(), 1u);
    EXPECT_EQ(tops[0].beat, 120.0);
    EXPECT_EQ(tops[0].bars, 1.0);
    EXPECT_EQ(tops[0].speed, a3t::NoteValue::sixteenth);
}

TEST(RulesV5, AnAnalysedRollIsAChainOfItsHitsNoteValuesEachFromAnotherDirection)
{
    auto bars = grooveBars();
    topsAttacksIn(bars, 38, 39, 4.0);
    topsAttacksIn(bars, 39, 40, 8.0); // 8ths, 16ths, 32nds into bar 40
    auto c = context();
    c.bars = &bars;
    const auto out = rulesv5::apply({}, analysisWith({event(analyze::EventKind::roll, 37, 40)}), c);
    const auto tops = onStem(out, 1);
    ASSERT_EQ(tops.size(), 3u);
    const a3t::NoteValue speeds[] = {a3t::NoteValue::eighth, a3t::NoteValue::sixteenth, a3t::NoteValue::thirtySecond};
    for (size_t i = 0; i < tops.size(); ++i)
    {
        EXPECT_EQ(tops[i].beat, 148.0 + 4.0 * (double)i);
        EXPECT_EQ(tops[i].bars, 1.0);
        EXPECT_EQ(tops[i].speed, speeds[i]);
        EXPECT_NE(tops[i].shape, a3t::Shape::orbit);
        EXPECT_GE(apart(hitAt(tops[i], 1e-6), 0.0), eventrules::hitClearanceDegrees) << i << ": not from home";
        if (i > 0)
            EXPECT_GE(apart(hitAt(tops[i], 1e-6), hitAt(tops[i - 1], 3.0 - 1e-6)), eventrules::hitClearanceDegrees)
                << i << ": not from where the hit before was";
    }
}

namespace
{
std::vector<a3t::Event> ofType(const std::vector<a3t::Event>& events, int stem, a3t::EventType type)
{
    std::vector<a3t::Event> result;
    for (const auto& e : events)
        if (e.stem == stem && e.type == type)
            result.push_back(e);
    return result;
}

bool steady(const a3t::Event& e)
{
    return e.type == a3t::EventType::shot && e.shape == a3t::Shape::rise && e.elevDepth == std::optional<double>(0.0);
}
} // namespace

// Round 2 (2026-12-21): a voice holds a position per phrase (the maintainer's "POS"), never a CROSS: it must not jump
// inside a sentence. A position and a STEADY shot from the same beat, the next phrase in another sector and height.
TEST(RulesV5, VocalPhrasesArePositionsEachInAnotherSectorAndHeight)
{
    // The vocals sing 6 beats, rest 2, from bar 10 to bar 20: five phrases.
    auto bars = grooveBars();
    quietIn(bars, 3, 0, 40);
    for (int start = 40; start < 80; start += 8)
        quietIn(bars, 3, start + 6, start + 8);
    quietIn(bars, 3, 80, 480);
    auto c = context();
    c.bars = &bars;
    const auto out = rulesv5::apply({}, analysisWith({}), c);
    const auto shots = ofType(out, 3, a3t::EventType::shot);
    const auto positions = ofType(out, 3, a3t::EventType::setpos);
    ASSERT_EQ(shots.size(), 5u);
    ASSERT_EQ(positions.size(), 5u);
    for (size_t i = 0; i < shots.size(); ++i)
    {
        EXPECT_EQ(shots[i].beat, 39.0 + 8.0 * (double)i) << "a beat ahead of the voice (round 3), into the rest before it";
        EXPECT_TRUE(steady(shots[i])) << "STEADY: the place held, no jump, no climb";
        EXPECT_EQ(shots[i].bars, 2.0) << "the lead beat, 6 beats and the return beat: 2 bars";
        EXPECT_EQ(positions[i].beat, shots[i].beat);
        EXPECT_EQ(positions[i].origin, a3t::Origin::prepared);
        if (i > 0)
        {
            EXPECT_NE(eventrules::sectorOf(positions[i].azimuth), eventrules::sectorOf(positions[i - 1].azimuth)) << i;
            EXPECT_GE(apart(positions[i].azimuth, positions[i - 1].azimuth), eventrules::voiceApartDegrees) << i;
            EXPECT_GE(std::abs(positions[i].elevation - positions[i - 1].elevation), eventrules::placeHeightStepDegrees) << i;
        }
    }
    const auto resets = ofType(out, 3, a3t::EventType::resetpos);
    ASSERT_EQ(resets.size(), 1u) << "back to its home after the last place; the others hand over to the next";
    EXPECT_EQ(resets[0].beat, 79.0);
}

TEST(RulesV5, AVoiceKeepsNoOtherMovement)
{
    auto bars = grooveBars(); // the vocals sound throughout: a held line, no phrase
    auto c = context();
    c.bars = &bars;
    const std::vector<a3t::Event> v4{prepared(3, 16, a3t::Shape::ping, 2), prepared(3, 48, a3t::Shape::orbit, 4),
                                     prepared(3, 96, a3t::Shape::rise, 4), prepared(3, 160, a3t::Shape::scat, 1)};
    EXPECT_TRUE(onStem(rulesv5::apply(v4, analysisWith({}), c), 3).empty());
}

// Acud bars 63-64: the floor drops a hit where the voice enters; the tops circle once in the bar before and end at the
// voice's position on its beat.
TEST(RulesV5, TheTopsLeadIntoAVoiceThatEntersOnADroppedHit)
{
    auto bars = grooveBars();
    quietIn(bars, 3, 0, 252);
    quietIn(bars, 3, 262, 480); // the voice sings from beat 252
    quietIn(bars, 2, 0, 480);
    bars.beatLevel[0][253] = -60.0;
    bars.beatLevel[0][254] = -60.0; // the floor drops two beats beside it
    auto c = context();
    c.bars = &bars;
    const auto out = rulesv5::apply({}, analysisWith({}), c);
    const auto voice = ofType(out, 3, a3t::EventType::setpos);
    ASSERT_EQ(voice.size(), 1u);
    EXPECT_EQ(voice[0].beat, 251.0) << "a beat ahead of the voice";
    const auto tops = ofType(out, 1, a3t::EventType::shot);
    ASSERT_EQ(tops.size(), 1u);
    EXPECT_EQ(tops[0].shape, a3t::Shape::orbit) << "the one ORBIT the drums get outside a breakdown";
    EXPECT_EQ(tops[0].beat, 247.0);
    EXPECT_EQ(tops[0].bars, 1.0);
    EXPECT_EQ(tops[0].speed, a3t::NoteValue::oneBar) << "one lap: it ends where it began";
    const auto start = ofType(out, 1, a3t::EventType::setpos);
    ASSERT_EQ(start.size(), 1u);
    EXPECT_EQ(start[0].beat, 247.0);
    EXPECT_EQ(start[0].azimuth, voice[0].azimuth) << "it ends at the voice's place";
    EXPECT_EQ(start[0].elevation, voice[0].elevation);
    const auto home = ofType(out, 1, a3t::EventType::resetpos);
    ASSERT_EQ(home.size(), 1u);
    EXPECT_EQ(home[0].beat, 251.0);
}

// Acud bars 113-122: in a breakdown the drums leave the groove for single hits; the maintainer: "nice events on the tops,
// vary them with ORBIT or POS plus elevation".
TEST(RulesV5, TheDrumsSparseHitsInABreakdownGetPlaces)
{
    auto bars = grooveBars();
    for (int beat = 40 * 4; beat < 48 * 4; ++beat)
    {
        bars.onsetsPerBeat[1][(size_t)beat] = beat % 8 == 0 ? 1.0 : 0.0; // a hit every other bar
        if (beat % 8 != 0)
            bars.beatLevel[1][(size_t)beat] -= 12.0; // ringing out
    }
    quietIn(bars, 2, 0, 480);
    quietIn(bars, 3, 0, 480);
    auto c = context();
    c.bars = &bars;
    const auto out = rulesv5::apply({}, analysisWith({event(analyze::EventKind::breakdown, 40, 48)}), c);
    const auto tops = ofType(out, 1, a3t::EventType::shot);
    const auto positions = ofType(out, 1, a3t::EventType::setpos);
    ASSERT_EQ(tops.size(), 4u) << "bars 40-47: a place every two bars";
    ASSERT_EQ(positions.size(), 4u);
    int orbits = 0;
    for (size_t i = 0; i < tops.size(); ++i)
    {
        EXPECT_EQ(tops[i].beat, 160.0 + 8.0 * (double)i);
        EXPECT_EQ(positions[i].beat, tops[i].beat);
        EXPECT_TRUE(steady(tops[i]) || tops[i].shape == a3t::Shape::orbit) << i;
        orbits += tops[i].shape == a3t::Shape::orbit ? 1 : 0;
    }
    EXPECT_LT(orbits, 4);
    EXPECT_TRUE(ofType(rulesv5::apply({}, analysisWith({}), c), 1, a3t::EventType::shot).empty()) << "no breakdown: the drums keep still";
}

// Faithless bar 124: the tops stem carries the main melody with the drums. A breakdown where it sounds without
// pulsing but no hit opens a bar moves nothing on it.
TEST(RulesV5, TheTopsMelodyInABreakdownStaysPut)
{
    auto bars = grooveBars();
    for (int beat = 40 * 4; beat < 48 * 4; ++beat)
        bars.onsetsPerBeat[1][(size_t)beat] = beat % 4 == 0 ? 0.0 : 1.0;
    quietIn(bars, 2, 0, 480);
    quietIn(bars, 3, 0, 480);
    auto c = context();
    c.bars = &bars;
    const auto out = rulesv5::apply({}, analysisWith({event(analyze::EventKind::breakdown, 40, 48)}), c);
    EXPECT_TRUE(onStem(out, 1).empty());
}

TEST(RulesV5, ADropEntersAtTheNoteValueTheMusicPlays)
{
    auto bars = grooveBars();
    for (int beat = 160; beat < 164; ++beat)
        bars.onsetsPerBeat[2][(size_t)beat] = 4.0; // the music plays 16ths into the drop
    auto c = context();
    c.bars = &bars;
    const auto out = rulesv5::apply({}, analysisWith({event(analyze::EventKind::drop, 40, 48)}), c);
    const auto* entry = shotAt(out, 2, 160.0);
    ASSERT_NE(entry, nullptr);
    EXPECT_EQ(entry->speed, a3t::NoteValue::sixteenth);
    EXPECT_TRUE(onStem(out, 1).empty()) << "the drums hold still";
}

// Faithless bars 160, 230, 232 and 241: a RISE on the tops, RISEs on an empty vocals stem and vocal ORBITs are the
// maintainer's own hand events: never touched. No rule places any of them.
TEST(RulesV5, NoRuleRisesTheTopsOrMovesAVoiceOtherThanToItsPlace)
{
    auto bars = grooveBars();
    quietIn(bars, 3, 0, 40);
    for (int start = 40; start < 80; start += 8)
        quietIn(bars, 3, start + 6, start + 8);
    quietIn(bars, 3, 80, 480);
    topsAttacksIn(bars, 38, 39, 4.0);
    topsAttacksIn(bars, 39, 40, 8.0);
    auto c = context();
    c.bars = &bars;
    const std::vector<a3t::Event> v4{prepared(1, 100, a3t::Shape::rise, 4), prepared(1, 120, a3t::Shape::orbit, 4),
                                     prepared(3, 200, a3t::Shape::orbit, 4), prepared(3, 300, a3t::Shape::rise, 4)};
    const auto out = rulesv5::apply(v4, everyKind(), c);
    for (const auto& e : out)
    {
        if (e.type != a3t::EventType::shot)
            continue;
        if (e.stem == 1)
            EXPECT_FALSE(e.shape == a3t::Shape::rise && !steady(e)) << "a RISE on the tops at " << e.beat;
        if (e.stem == 1 && e.shape == a3t::Shape::orbit)
            EXPECT_FALSE(ofType(out, 1, a3t::EventType::setpos).empty()) << "a tops ORBIT only as a place";
        if (e.stem == 3)
            EXPECT_TRUE(steady(e)) << "a voice moved at " << e.beat;
    }
}

TEST(RulesV5, APlaceKeepsClearOfAHandEventOnItsStem)
{
    auto bars = grooveBars();
    quietIn(bars, 3, 0, 40);
    for (int start = 40; start < 80; start += 8)
        quietIn(bars, 3, start + 6, start + 8);
    quietIn(bars, 3, 80, 480);
    auto c = context();
    c.bars = &bars;
    auto hand = prepared(3, 50, a3t::Shape::orbit, 1);
    hand.origin = a3t::Origin::hand;
    c.hand = {hand};
    c.handSlots = {{3, 50.0}};
    const auto out = rulesv5::apply({}, analysisWith({}), c);
    for (const auto& e : ofType(out, 3, a3t::EventType::shot))
        EXPECT_FALSE(e.beat < 54.0 && e.beat + e.bars * 4.0 > 50.0) << "a place over the hand shot at " << e.beat;
    EXPECT_EQ(ofType(out, 3, a3t::EventType::shot).size(), 4u) << "the place at 47 overlaps it; 39, 55, 63 and 71 do not";
}

TEST(RulesV5, APhraseGivesWayToABuildUpsRiseAndTakesAPreparedShotsPlace)
{
    auto bars = grooveBars();
    quietIn(bars, 2, 0, 128);
    quietIn(bars, 2, 136, 480); // the music plays bars 32-33 only, as the build-up starts
    quietIn(bars, 3, 0, 40);
    quietIn(bars, 3, 48, 480); // the vocals sing bars 10-11
    auto c = context();
    c.bars = &bars;
    const std::vector<a3t::Event> v4{prepared(3, 40, a3t::Shape::orbit, 4)};
    const auto out = rulesv5::apply(v4, analysisWith({event(analyze::EventKind::buildUp, 32, 40)}), c);
    const auto music = onStem(out, 2);
    ASSERT_EQ(music.size(), 1u);
    EXPECT_EQ(music[0].shape, a3t::Shape::rise);
    const auto vocals = ofType(out, 3, a3t::EventType::shot);
    ASSERT_EQ(vocals.size(), 1u);
    EXPECT_TRUE(steady(vocals[0])) << "the phrase's place replaces v4's orbit over it";
}

TEST(RulesV5, NoStemMovesTheSameWayMoreThanThreeTimesInARow)
{
    std::vector<a3t::Event> v4;
    for (int i = 0; i < 8; ++i)
        v4.push_back(prepared(2, 16.0 * i, a3t::Shape::orbit, 2));
    const auto out = rulesv5::apply(v4, analysisWith({}), context());
    int run = 0, longest = 0;
    const a3t::Event* before = nullptr;
    for (const auto& e : onStem(out, 2))
    {
        run = before && before->shape == e.shape && before->reversed == e.reversed ? run + 1 : 1;
        longest = std::max(longest, run);
        before = &e;
    }
    EXPECT_LE(longest, 3);
}

TEST(RulesV5, StepsThreeAndFourAreTheSameEveryRun)
{
    auto bars = grooveBars();
    topsAttacksIn(bars, 30, 31, 4.0);
    quietIn(bars, 3, 0, 40);
    for (int start = 40; start < 80; start += 8)
        quietIn(bars, 3, start + 6, start + 8);
    quietIn(bars, 3, 80, 480);
    auto c = context();
    c.bars = &bars;
    const std::vector<a3t::Event> v4{prepared(1, 120, a3t::Shape::scat, 4), prepared(2, 0, a3t::Shape::orbit, 4)};
    EXPECT_EQ(rulesv5::apply(v4, everyKind(), c), rulesv5::apply(v4, everyKind(), c));
}

// --- round 3 (2026-12-21): sustained music is panned in one piece; every vocal chop at its own place -----------------

namespace
{
// The bars of grooveBars with the music held (no attack) where it sounds, the rest of the stems as they are.
eventrules::Bars heldMusic()
{
    auto bars = grooveBars();
    bars.onsetsPerBeat[2].assign(480, 0.0);
    return bars;
}

// Where `e` (a shot of `events`, sorted) stands t beats in, from the position in force on its beat.
spatial::Pose playedAt(const std::vector<a3t::Event>& events, const a3t::Event& e, double t)
{
    const auto home = a3t::poseAt(events, e.stem, e.beat, {});
    motionlite::ElevationMod elev;
    elev.base = e.elevBase ? std::optional<float>((float)*e.elevBase) : std::nullopt;
    elev.depth = e.elevDepth ? std::optional<float>((float)*e.elevDepth) : std::nullopt;
    elev.rate = e.elevRate;
    elev.invert = e.elevInvert;
    return motionlite::shapePose(a3tadapter::shapeOf(e.shape), spatial::Pose{(float)home.azimuth, (float)home.elevation, 60.0f}, t,
                                 e.bars * 4.0, e.seed, e.reversed, e.speed, elev);
}

bool hops(const a3t::Event& e)
{
    return e.shape == a3t::Shape::ping || e.shape == a3t::Shape::scat;
}

// Consecutive shots of `stem` where the next starts where the last ended but somewhere else (over 1 degree). A hop (a
// drop's entry) jumps on purpose: its seams are not counted.
int jumpsAtSeams(const std::vector<a3t::Event>& events, int stem)
{
    const auto shots = ofType(events, stem, a3t::EventType::shot);
    int jumps = 0;
    for (size_t i = 1; i < shots.size(); ++i)
    {
        const auto& before = shots[i - 1];
        if (before.beat + before.bars * 4.0 != shots[i].beat || hops(before) || hops(shots[i]))
            continue;
        const auto end = playedAt(events, before, before.bars * 4.0 - 1e-6);
        const auto start = playedAt(events, shots[i], 1e-6);
        jumps += apart(end.azimuth, start.azimuth) > 1.0 || std::abs(end.elevation - start.elevation) > 1.0 ? 1 : 0;
    }
    return jumps;
}
} // namespace

// Art Of Trance bars 1-16: a pad on the music stem with no attack. Round 2 gave it a 1-bar CROSS and, two bars on, an
// ORBIT from home: a jump inside the pad. Now: slow ORBITs from its first beat to its last, chained, no jump.
TEST(RulesV5, AHeldPadIsPannedInOnePieceFromItsFirstToItsLastBeat)
{
    auto bars = heldMusic();
    quietIn(bars, 2, 0, 8);
    quietIn(bars, 2, 72, 480);
    quietIn(bars, 3, 0, 480);
    auto c = context();
    c.bars = &bars;
    const std::vector<a3t::Event> v4{prepared(2, 8, a3t::Shape::ping, 1), prepared(2, 32, a3t::Shape::orbit, 4)};
    const auto out = rulesv5::apply(v4, analysisWith({}), c);
    const auto shots = ofType(out, 2, a3t::EventType::shot);
    ASSERT_FALSE(shots.empty());
    EXPECT_EQ(shots.front().beat, 8.0) << "from its first audible beat";
    double covered = 0;
    for (const auto& e : shots)
    {
        EXPECT_EQ(e.shape, a3t::Shape::orbit) << e.beat << ": no hop inside held audio";
        EXPECT_GE(a3t::lengthInBeats(e.speed), 16.0) << e.beat << ": slow";
        EXPECT_NE(findAt(ofType(out, 2, a3t::EventType::setpos), 2, e.beat), nullptr) << e.beat << ": it starts from a position";
        covered += e.bars * 4.0;
    }
    EXPECT_EQ(covered, 64.0) << "to its last audible beat";
    EXPECT_EQ(jumpsAtSeams(out, 2), 0);
    EXPECT_TRUE(std::any_of(shots.begin(), shots.end(), [](const a3t::Event& e) { return e.elevDepth.value_or(0.0) > 0.0; }))
        << "its height waves";
}

// "A jump inside spherical audio must be deliberate and related to the music": a drop's entry is; it stays, and the
// sweep goes on after it from where it was.
TEST(RulesV5, ADropEntryIsTheOnlyChangeOfPlaceInASweep)
{
    auto bars = heldMusic();
    quietIn(bars, 2, 200, 480);
    quietIn(bars, 3, 0, 480);
    auto c = context();
    c.bars = &bars;
    const auto out = rulesv5::apply({}, analysisWith({event(analyze::EventKind::drop, 30, 38)}), c);
    const auto* entry = shotAt(out, 2, 120);
    ASSERT_NE(entry, nullptr);
    EXPECT_EQ(entry->shape, a3t::Shape::ping);
    const auto shots = ofType(out, 2, a3t::EventType::shot);
    const a3t::Event* before = nullptr;
    const a3t::Event* after = nullptr;
    for (const auto& e : shots)
    {
        if (e.beat + e.bars * 4.0 == 120.0)
            before = &e;
        if (e.beat == 124.0)
            after = &e;
    }
    ASSERT_NE(before, nullptr) << "a piece ends where the entry starts";
    ASSERT_NE(after, nullptr) << "and one starts where it ends";
    EXPECT_LT(apart(playedAt(out, *before, before->bars * 4.0 - 1e-6).azimuth, playedAt(out, *after, 1e-6).azimuth), 1.0);
    EXPECT_EQ(jumpsAtSeams(out, 2), 0);
}

TEST(RulesV5, RhythmicMusicKeepsItsHops)
{
    auto bars = heldMusic();
    for (int beat = 80; beat < 120; ++beat)
        bars.onsetsPerBeat[2][(size_t)beat] = 4.0; // bars 20-29 play 16ths
    quietIn(bars, 3, 0, 480);
    auto c = context();
    c.bars = &bars;
    const auto out = rulesv5::apply({prepared(2, 88, a3t::Shape::ping, 2)}, analysisWith({}), c);
    const auto* cross = shotAt(out, 2, 88);
    ASSERT_NE(cross, nullptr);
    EXPECT_EQ(cross->shape, a3t::Shape::ping);
    for (const auto& e : ofType(out, 2, a3t::EventType::shot))
        if (e.shape == a3t::Shape::orbit)
            EXPECT_FALSE(e.beat < 120.0 && e.beat + e.bars * 4.0 > 80.0) << "a sweep in the rhythmic part at " << e.beat;
}

TEST(RulesV5, ASweepKeepsClearOfAHandShotAndOffAStemWithAHandPosition)
{
    auto bars = heldMusic();
    quietIn(bars, 3, 0, 480);
    auto c = context();
    c.bars = &bars;
    auto hand = prepared(2, 100, a3t::Shape::rise, 1);
    hand.origin = a3t::Origin::hand;
    c.hand = {hand};
    c.handSlots = {{2, 100.0}};
    const auto out = rulesv5::apply({}, analysisWith({}), c);
    EXPECT_FALSE(ofType(out, 2, a3t::EventType::shot).empty());
    for (const auto& e : ofType(out, 2, a3t::EventType::shot))
        EXPECT_FALSE(e.beat < 104.0 && e.beat + e.bars * 4.0 > 98.0) << "a sweep over the hand shot at " << e.beat;

    a3t::Event position;
    position.type = a3t::EventType::setpos;
    position.stem = 2;
    position.beat = 300;
    c.hand = {position};
    c.handSlots = {};
    EXPECT_TRUE(onStem(rulesv5::apply({}, analysisWith({}), c), 2).empty()) << "its home is the hand's";
}

// Faithless bars 155-178: a one-beat vocal chop in every bar. Each gets its own place, far from the one before, the
// places chained (the jump falls in the quiet beats between).
TEST(RulesV5, EveryVocalChopIsAtItsOwnPlaceFarFromTheLast)
{
    auto bars = grooveBars();
    quietIn(bars, 2, 0, 480);
    quietIn(bars, 3, 0, 480);
    for (int chop = 100; chop < 196; chop += 4)
        bars.beatLevel[3][(size_t)chop] = -15.0;
    auto c = context();
    c.bars = &bars;
    const auto out = rulesv5::apply({}, analysisWith({}), c);
    const auto positions = ofType(out, 3, a3t::EventType::setpos);
    const auto shots = ofType(out, 3, a3t::EventType::shot);
    ASSERT_EQ(shots.size(), 24u);
    ASSERT_EQ(positions.size(), 24u);
    for (size_t i = 0; i < shots.size(); ++i)
    {
        EXPECT_TRUE(steady(shots[i]));
        EXPECT_EQ(shots[i].beat, 99.0 + 4.0 * (double)i);
        if (i > 0)
            EXPECT_GE(apart(positions[i].azimuth, positions[i - 1].azimuth), eventrules::voiceApartDegrees) << i;
    }
    EXPECT_EQ(ofType(out, 3, a3t::EventType::resetpos).size(), 1u) << "chained: home only after the last";
}

// Faithless bar 158.75: a prepared CROSS started inside the maintainer's own 8-bar music ORBIT from bar 153 and cut it
// off. On the swept stem a prepared shot inside a hand shot gives way: the hand shot plays to its end.
TEST(RulesV5, NoPreparedShotCutsAHandShotOfTheSweptStemShort)
{
    auto bars = heldMusic();
    quietIn(bars, 3, 0, 480);
    auto c = context();
    c.bars = &bars;
    auto hand = prepared(2, 100, a3t::Shape::orbit, 8);
    hand.origin = a3t::Origin::hand;
    c.hand = {hand};
    c.handSlots = {{2, 100.0}};
    const auto out = rulesv5::apply({prepared(2, 123, a3t::Shape::ping, 1)}, analysisWith({}), c);
    for (const auto& e : ofType(out, 2, a3t::EventType::shot))
        EXPECT_FALSE(e.beat >= 100.0 && e.beat < 132.0) << "a prepared shot inside the hand ORBIT at " << e.beat;
}

namespace
{
// `r` with the server's curves (plan v6) on the context's beats (0.5 + 0.5 i s, 480 of them): each stem's centroid by
// `hz` (stem slot, beat), every stem at -12 dB.
analyze::Result withCurves(analyze::Result r, const std::function<double(int, int)>& hz)
{
    constexpr int beats = 480;
    r.beats.clear();
    for (int i = 0; i < beats; ++i)
        r.beats.push_back(0.5 + 0.5 * i);
    juce::Array<juce::var> stems;
    const char* roles[] = {"bass", "drums", "music", "vocals"};
    for (int slot = 0; slot < 4; ++slot)
    {
        juce::Array<juce::var> level, onsets, centroid, flatness;
        for (int i = 0; i < beats; ++i)
        {
            level.add(-12.0);
            onsets.add(0);
            centroid.add(hz(slot, i));
            flatness.add(0.1);
        }
        auto* stem = new juce::DynamicObject();
        stem->setProperty("name", roles[slot]);
        stem->setProperty("role", roles[slot]);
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

// 500 Hz, but from bar 24 to the drop at bar 32 climbing two octaves, back to 500 Hz at the drop.
double buildUpHz(int, int beat)
{
    return beat >= 96 && beat < 128 ? 500.0 * std::pow(4.0, (beat - 96) / 32.0) : 500.0;
}

// The height the stem's sweep has at the end of the last piece before `beat`, as the player turns it.
double heightBefore(const std::vector<a3t::Event>& events, int stem, double beat)
{
    for (const auto& e : ofType(events, stem, a3t::EventType::shot))
        if (e.beat + e.bars * 4.0 == beat)
            return playedAt(events, e, e.bars * 4.0 - 1e-6).elevation;
    return -1.0;
}
} // namespace

// Plan v6, step 3: "a build-up with pitch rise should pull elevation along". The music's sweep climbs with its
// brightness into the drop, piece by piece and without a jump; the drop's entry brings it back.
TEST(RulesV5, AMusicSweepClimbsWithItsBrightnessIntoTheDropAndTheDropBringsItBack)
{
    auto bars = heldMusic();
    quietIn(bars, 3, 0, 480);
    auto c = context();
    c.bars = &bars;
    const auto drop = analysisWith({event(analyze::EventKind::drop, 32, 40)});
    const auto plain = rulesv5::apply({}, drop, c);
    const auto bright = rulesv5::apply({}, withCurves(drop, buildUpHz), c);
    EXPECT_EQ(jumpsAtSeams(bright, 2), 0);
    EXPECT_GT(heightBefore(bright, 2, 128), heightBefore(plain, 2, 128) + 20.0) << "the build-up lifts the music";
    EXPECT_GE(heightBefore(bright, 2, 128), 60.0);
    double last = -1.0;
    for (const auto& e : ofType(bright, 2, a3t::EventType::setpos))
        if (e.beat >= 96 && e.beat < 128)
        {
            EXPECT_GE(e.elevation, last) << "the climb falls back at " << e.beat;
            last = e.elevation;
        }
    const auto* entry = shotAt(bright, 2, 128);
    ASSERT_NE(entry, nullptr);
    ASSERT_TRUE(entry->elevBase.has_value()) << "the drop's CROSS names its height";
    EXPECT_LT(*entry->elevBase, heightBefore(bright, 2, 128) - 20.0) << "the drop brings the height back";
}

// Without curves (or with curves the reader cannot use) the rules write what they wrote before.
TEST(RulesV5, CurvesThatDoNotFitTheBeatsChangeNothing)
{
    auto bars = heldMusic();
    quietIn(bars, 3, 0, 480);
    auto c = context();
    c.bars = &bars;
    const auto drop = analysisWith({event(analyze::EventKind::drop, 32, 40)});
    auto broken = withCurves(drop, buildUpHz);
    broken.curves.getDynamicObject()->setProperty("beat_count", 7);
    EXPECT_EQ(rulesv5::apply({}, broken, c), rulesv5::apply({}, drop, c));
}

// A voice's place sits as high as the voice is bright there.
TEST(RulesV5, AVoicePlaceSitsAsHighAsTheVoiceIsBright)
{
    auto bars = grooveBars();
    quietIn(bars, 3, 0, 40);
    for (int start = 40; start < 80; start += 8)
        quietIn(bars, 3, start + 6, start + 8);
    quietIn(bars, 3, 80, 480);
    auto c = context();
    c.bars = &bars;
    const auto voiceHz = [](int slot, int beat) { return slot == 3 && beat >= 64 ? 3000.0 : 300.0; };
    const auto out = rulesv5::apply({}, withCurves(analysisWith({}), voiceHz), c);
    const auto positions = ofType(out, 3, a3t::EventType::setpos);
    ASSERT_EQ(positions.size(), 5u);
    EXPECT_LE(positions[0].elevation, eventrules::placeBrightJitterDegrees) << "dark: near the horizon";
    EXPECT_GE(positions[4].elevation, eventrules::placeMaxElevationDegrees - eventrules::placeBrightJitterDegrees) << "bright: high";
}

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

TEST(RulesV5, DropsCrossThenScatterByTurns)
{
    const auto out = rulesv5::apply({}, analysisWith({event(analyze::EventKind::drop, 40, 48), event(analyze::EventKind::drop, 60, 68),
                                                      event(analyze::EventKind::drop, 80, 88)}),
                                    context());
    ASSERT_EQ(out.size(), 3u);
    EXPECT_EQ(out[0].shape, a3t::Shape::ping);
    EXPECT_EQ(out[0].bars, 1.0);
    EXPECT_EQ(out[0].beat, 160.0);
    EXPECT_EQ(out[1].shape, a3t::Shape::scat);
    EXPECT_EQ(out[1].bars, 4.0);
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

TEST(RulesV5, ADropSwellsTheTopsCrossOncePerPhrase)
{
    // The drop's own CROSS (1 bar) swells once, shallower; a prepared 4-bar CROSS on the tops in the drop swells as
    // the tile's SWELL; the vocals' CROSS and a tops CROSS after the drop keep their height.
    const std::vector<a3t::Event> v4{prepared(1, 168, a3t::Shape::ping, 4), prepared(3, 168, a3t::Shape::ping, 1),
                                     prepared(1, 200, a3t::Shape::ping, 1)};
    const auto out = rulesv5::apply(v4, analysisWith({event(analyze::EventKind::drop, 40, 48)}), context());
    const auto* own = findAt(out, 1, 160);
    ASSERT_NE(own, nullptr);
    EXPECT_EQ(own->elevDepth, std::optional<double>(15.0));
    EXPECT_FALSE(own->elevBase.has_value());
    EXPECT_FALSE(own->elevInvert);
    EXPECT_EQ(own->elevRate, std::nullopt) << "SHOT: one wave across its bar";
    const auto* phrase = findAt(out, 1, 168);
    ASSERT_NE(phrase, nullptr);
    EXPECT_EQ(phrase->elevDepth, std::optional<double>(60.0));
    EXPECT_EQ(phrase->elevRate, std::nullopt) << "SHOT: one wave across its phrase";
    EXPECT_FALSE(findAt(out, 3, 168)->elevDepth.has_value());
    EXPECT_FALSE(findAt(out, 1, 200)->elevDepth.has_value());
}

TEST(RulesV5, ADropsScatterKeepsItsOwnHeight)
{
    const auto out = rulesv5::apply({}, analysisWith({event(analyze::EventKind::drop, 40, 48), event(analyze::EventKind::drop, 60, 68)}),
                                    context());
    ASSERT_EQ(out.size(), 2u);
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
    // A v4 orbit on the tops from beat 156 (4 bars) meets the drop's CROSS at 160; the vocals' one stays.
    const std::vector<a3t::Event> v4{prepared(1, 156), prepared(3, 160), prepared(1, 200)};
    const auto out = rulesv5::apply(v4, analysisWith({event(analyze::EventKind::drop, 40, 48)}), context());
    EXPECT_EQ(findAt(out, 1, 156), nullptr);
    ASSERT_NE(findAt(out, 1, 160), nullptr);
    EXPECT_EQ(findAt(out, 1, 160)->shape, a3t::Shape::ping);
    EXPECT_NE(findAt(out, 3, 160), nullptr);
    EXPECT_NE(findAt(out, 1, 200), nullptr);
}

TEST(RulesV5, NothingLandsNearAHandShot)
{
    auto c = context();
    c.handSlots = {{1, 161.0}};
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
    EXPECT_GE(tops, 3);
}

TEST(RulesV5, NothingLandsWhereItsStemIsSilent)
{
    // The music is silent where the build-up starts (beat 64), the tops where the first drop lands (beat 96), the
    // bass where the first breakdown starts (beat 8): none of those three is placed; the roll and the second
    // breakdown are (the drops are no deviation: the drums hold still there, step 3).
    const auto bars = loudBars({{2, 64}, {1, 96}, {0, 8}});
    auto c = context();
    c.bars = &bars;
    const auto out = rulesv5::apply({}, everyKind(), c);
    EXPECT_EQ(findAt(out, 2, 64), nullptr);
    EXPECT_EQ(findAt(out, 1, 96), nullptr);
    EXPECT_EQ(findAt(out, 0, 8), nullptr);
    EXPECT_NE(findAt(out, 1, 144), nullptr) << "the roll's tops sound";
    EXPECT_NE(findAt(out, 0, 200), nullptr) << "the second breakdown's bass sounds";
    for (const auto& e : out)
        EXPECT_FALSE(eventrules::silentOn(bars, e.stem, e.beat)) << e.stem << " " << e.beat;
}

TEST(RulesV5, ASilentEventsShotTakesNothingsPlace)
{
    // The drop's CROSS would land where the tops are silent: it is not placed, and the prepared tops shot it would
    // have replaced stays.
    auto bars = loudBars({{1, 160}});
    bars.flux[39] = 3.0; // a fill on the phrase's last bar: the drums may move there (step 3)
    auto c = context();
    c.bars = &bars;
    const std::vector<a3t::Event> v4{prepared(1, 158, a3t::Shape::ping, 1)};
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
    // tops CROSS; the vocals' shot stays.
    const auto bars = grooveBars();
    auto c = context();
    c.bars = &bars;
    const std::vector<a3t::Event> v4{prepared(1, 200, a3t::Shape::ping, 1), prepared(3, 300, a3t::Shape::orbit, 2)};
    const auto out = rulesv5::apply(v4, analysisWith({event(analyze::EventKind::drop, 40, 48)}), c);
    EXPECT_TRUE(onStem(out, 1).empty());
    EXPECT_EQ(onStem(out, 3).size(), 1u);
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

TEST(RulesV5, VocalPhrasesAreHeldPlacesEachInAnotherSector)
{
    // The vocals sing 6 beats, rest 2, from bar 10 to bar 20: five phrases.
    auto bars = grooveBars();
    quietIn(bars, 3, 0, 40);
    for (int start = 40; start < 80; start += 8)
        quietIn(bars, 3, start + 6, start + 8);
    quietIn(bars, 3, 80, 480);
    auto c = context();
    c.bars = &bars;
    const auto vocals = onStem(rulesv5::apply({}, analysisWith({}), c), 3);
    ASSERT_EQ(vocals.size(), 5u);
    for (size_t i = 0; i < vocals.size(); ++i)
    {
        EXPECT_EQ(vocals[i].beat, 40.0 + 8.0 * (double)i);
        EXPECT_EQ(vocals[i].shape, a3t::Shape::ping);
        EXPECT_EQ(vocals[i].bars, 2.0) << "6 beats and the return beat: 2 bars, home in the pause";
        EXPECT_DOUBLE_EQ(a3t::lengthInBeats(vocals[i].speed), 8.0) << "one hit held: a place";
        if (i > 0)
            EXPECT_NE(eventrules::sectorOf(hitAt(vocals[i], 1e-6)), eventrules::sectorOf(hitAt(vocals[i - 1], 1e-6))) << i;
    }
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
    const auto vocals = onStem(out, 3);
    ASSERT_EQ(vocals.size(), 1u);
    EXPECT_EQ(vocals[0].shape, a3t::Shape::ping) << "the phrase's place replaces v4's orbit over it";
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

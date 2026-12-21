// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "AnalyzeResult.h"

#include <gtest/gtest.h>

namespace
{
const char* goodJson = R"({
  "schema": 1,
  "analyzer": {"name": "a3-analyze", "version": "1", "beats": "beat-this", "events": "a3-features-1"},
  "tempo": {"bpm": 128.0, "confidence": 0.9},
  "beats": [0.47, 0.94, 1.41, 1.88, 2.34],
  "downbeats": [0.47, 2.34],
  "events": [
    {"kind": "build-up", "start": 61.2, "end": 76.5, "start_bar": 32, "end_bar": 40, "confidence": 0.8,
     "evidence": {"bass_energy_rise_db": 6.1, "onset_density_per_beat": [1, 2, 2, 4, 4, 8]}},
    {"kind": "roll", "start": 72.7, "end": 76.5, "start_bar": 38, "end_bar": 40, "confidence": 0.6},
    {"kind": "drop", "start": 76.5, "end": 91.5, "start_bar": 40, "end_bar": 48, "confidence": 0.95},
    {"kind": "breakdown", "start": 120.0, "end": 135.0, "start_bar": 63, "end_bar": 71, "confidence": 0.4}
  ],
  "future_field": {"anything": true}
})";

juce::var good() { return juce::JSON::parse(juce::String(goodJson)); }

juce::String refusalOf(const juce::var& json)
{
    const auto parsed = analyze::parse(json);
    if (const auto* why = std::get_if<juce::String>(&parsed))
        return *why;
    return {};
}

juce::var& eventAt(const juce::var& json, int index) { return json["events"].getArray()->getReference(index); }

void set(const juce::var& object, const char* name, const juce::var& value) { object.getDynamicObject()->setProperty(name, value); }
} // namespace

TEST(AnalyzeResult, AGoodResultReadsWithEveryField)
{
    const auto parsed = analyze::parse(juce::String(goodJson));
    ASSERT_TRUE(std::holds_alternative<analyze::Result>(parsed)) << std::get<juce::String>(parsed);
    const auto& r = std::get<analyze::Result>(parsed);
    EXPECT_EQ(r.schema, 1);
    EXPECT_EQ(r.analyzer.name, "a3-analyze");
    EXPECT_EQ(r.analyzer.beats, "beat-this");
    EXPECT_DOUBLE_EQ(r.bpm, 128.0);
    EXPECT_DOUBLE_EQ(r.tempoConfidence, 0.9);
    EXPECT_EQ(r.beats.size(), 5u);
    EXPECT_EQ(r.downbeats.size(), 2u);
    ASSERT_EQ(r.events.size(), 4u);
    EXPECT_EQ(r.events[0].kind, analyze::EventKind::buildUp);
    EXPECT_EQ(r.events[0].startBar, 32);
    EXPECT_EQ(r.events[0].endBar, 40);
    EXPECT_DOUBLE_EQ(r.events[0].start, 61.2);
    EXPECT_EQ(r.events[1].kind, analyze::EventKind::roll);
    EXPECT_EQ(r.events[2].kind, analyze::EventKind::drop);
    EXPECT_EQ(r.events[3].kind, analyze::EventKind::breakdown);
    EXPECT_DOUBLE_EQ(r.events[3].confidence, 0.4);
}

TEST(AnalyzeResult, ARoundTripGivesTheSameResult)
{
    const auto first = std::get<analyze::Result>(analyze::parse(good()));
    const auto again = analyze::parse(analyze::toJson(first));
    ASSERT_TRUE(std::holds_alternative<analyze::Result>(again)) << std::get<juce::String>(again);
    EXPECT_EQ(std::get<analyze::Result>(again), first);
    EXPECT_FALSE(analyze::toJson(first).contains("future_field")) << "unknown fields are not carried";
}

TEST(AnalyzeResult, UnknownFieldsAnywhereAreIgnored)
{
    auto json = good();
    set(json["tempo"], "method", "autocorrelation");
    set(eventAt(json, 1), "label_v2", "snare roll");
    EXPECT_EQ(refusalOf(json), "");
}

TEST(AnalyzeResult, TheServersAnalysisExampleReadsWithItsCurves)
{
    // API 1.2 documents carry "curves" (per-stem curves): the reader keeps them (plan v6) and must not refuse them.
    const auto file = juce::File(A3TUNES_FIXTURES_DIR).getChildFile("separation-api-v1/analysis.json");
    const auto json = juce::JSON::parse(file.loadFileAsString())["response"]["json"];
    ASSERT_TRUE(json["curves"].isObject());
    EXPECT_EQ(refusalOf(json), "");
}

TEST(AnalyzeResult, TheCurvesSurviveTheRoundTripSoTheStoredAnalysisKeepsThem)
{
    // Plan v6: the rules read the curves from the analysis stored in the .a3mkv (AnalyzeStore.h), which is toVar's.
    const auto file = juce::File(A3TUNES_FIXTURES_DIR).getChildFile("separation-api-v1/analysis.json");
    const auto json = juce::JSON::parse(file.loadFileAsString())["response"]["json"];
    const auto parsed = analyze::parse(json);
    ASSERT_TRUE(std::holds_alternative<analyze::Result>(parsed));
    const auto stored = analyze::toVar(std::get<analyze::Result>(parsed));
    EXPECT_EQ(juce::JSON::toString(stored["curves"], true), juce::JSON::toString(json["curves"], true));
    const auto again = analyze::parse(stored);
    ASSERT_TRUE(std::holds_alternative<analyze::Result>(again));
    EXPECT_EQ(std::get<analyze::Result>(again), std::get<analyze::Result>(parsed));
}

TEST(AnalyzeResult, ResultsWithOtherCurvesDiffer)
{
    auto json = good();
    const auto without = std::get<analyze::Result>(analyze::parse(json));
    auto* curves = new juce::DynamicObject();
    curves->setProperty("beat_count", 5);
    set(json, "curves", juce::var(curves));
    EXPECT_NE(std::get<analyze::Result>(analyze::parse(json)), without);
    EXPECT_FALSE(analyze::toVar(without).getDynamicObject()->hasProperty("curves")) << "none stored where none came";
}

TEST(AnalyzeResult, ACurvesObjectInADocumentIsIgnored)
{
    auto json = good();
    auto* curves = new juce::DynamicObject();
    curves->setProperty("beat_count", 2);
    set(json, "curves", juce::var(curves));
    EXPECT_EQ(refusalOf(json), "");
    set(json, "curves", juce::var());
    EXPECT_EQ(refusalOf(json), "") << "curves: null, as in a partial analysis";
}

TEST(AnalyzeResult, NoEventsAndNoBeatsAreAResultToo)
{
    auto json = good();
    set(json, "events", juce::Array<juce::var>());
    EXPECT_EQ(refusalOf(json), "");
}

TEST(AnalyzeResult, AnotherSchemaIsRefused)
{
    auto json = good();
    set(json, "schema", 2);
    EXPECT_TRUE(refusalOf(json).contains("schema")) << refusalOf(json);
    set(json, "schema", "1");
    EXPECT_NE(refusalOf(json), "");
}

TEST(AnalyzeResult, NoJsonObjectIsRefused)
{
    EXPECT_NE(refusalOf(juce::JSON::parse("[1, 2]")), "");
    const auto parsed = analyze::parse(juce::String("{not json"));
    EXPECT_TRUE(std::holds_alternative<juce::String>(parsed));
}

TEST(AnalyzeResult, AConfidenceOutsideZeroToOneIsRefused)
{
    for (const auto bad : {juce::var(1.5), juce::var(-0.1), juce::var("high"), juce::var()})
    {
        auto json = good();
        set(eventAt(json, 0), "confidence", bad);
        EXPECT_TRUE(refusalOf(json).contains("confidence")) << refusalOf(json);
    }
    auto json = good();
    set(json["tempo"], "confidence", 2.0);
    EXPECT_TRUE(refusalOf(json).contains("confidence"));
}

TEST(AnalyzeResult, EventsOutOfOrderAreRefused)
{
    auto json = good();
    auto& events = *json["events"].getArray();
    std::swap(events.getReference(0), events.getReference(2));
    EXPECT_TRUE(refusalOf(json).contains("sorted")) << refusalOf(json);
}

TEST(AnalyzeResult, TwoEventsOfOneKindThatOverlapAreRefused)
{
    auto json = good();
    auto copy = juce::JSON::parse(juce::JSON::toString(eventAt(json, 2)));
    set(copy, "start", 80.0);
    set(copy, "start_bar", 42);
    set(copy, "end_bar", 50);
    set(copy, "end", 95.0);
    json["events"].getArray()->insert(3, copy);
    EXPECT_TRUE(refusalOf(json).contains("overlap")) << refusalOf(json);
}

TEST(AnalyzeResult, EventsOfDifferentKindsMayOverlap)
{
    // The roll (bars 38-40) sits inside the build-up (32-40) in the good result.
    EXPECT_EQ(refusalOf(good()), "");
}

TEST(AnalyzeResult, OneEventEndingWhereTheNextOfItsKindStartsIsNoOverlap)
{
    auto json = good();
    auto copy = juce::JSON::parse(juce::JSON::toString(eventAt(json, 2)));
    set(copy, "start", 91.5);
    set(copy, "end", 100.0);
    set(copy, "start_bar", 48);
    set(copy, "end_bar", 52);
    json["events"].getArray()->insert(3, copy);
    EXPECT_EQ(refusalOf(json), "");
}

TEST(AnalyzeResult, NonIntegerBarsAreRefused)
{
    auto json = good();
    set(eventAt(json, 0), "start_bar", 32.5);
    EXPECT_TRUE(refusalOf(json).contains("bar")) << refusalOf(json);
    json = good();
    set(eventAt(json, 0), "end_bar", "40");
    EXPECT_TRUE(refusalOf(json).contains("bar"));
}

TEST(AnalyzeResult, BarsThatRunBackwardsOrNegativeAreRefused)
{
    auto json = good();
    set(eventAt(json, 0), "end_bar", 30);
    EXPECT_NE(refusalOf(json), "");
    json = good();
    set(eventAt(json, 0), "start_bar", -1);
    EXPECT_NE(refusalOf(json), "");
}

TEST(AnalyzeResult, AnUnknownKindIsRefused)
{
    auto json = good();
    set(eventAt(json, 0), "kind", "riser");
    EXPECT_TRUE(refusalOf(json).contains("kind")) << refusalOf(json);
}

TEST(AnalyzeResult, TimesThatRunBackwardsAreRefused)
{
    auto json = good();
    set(eventAt(json, 0), "end", 10.0);
    EXPECT_NE(refusalOf(json), "");
    json = good();
    set(eventAt(json, 0), "start", -3.0);
    EXPECT_NE(refusalOf(json), "");
}

TEST(AnalyzeResult, BeatsThatAreNotIncreasingAreRefused)
{
    auto json = good();
    set(json, "beats", juce::Array<juce::var>({0.5, 0.4}));
    EXPECT_TRUE(refusalOf(json).contains("beats")) << refusalOf(json);
    json = good();
    set(json, "downbeats", juce::Array<juce::var>({0.5, "1.0"}));
    EXPECT_TRUE(refusalOf(json).contains("downbeats"));
}

TEST(AnalyzeResult, MissingPartsAreRefused)
{
    for (const auto* name : {"analyzer", "tempo", "beats", "downbeats", "events"})
    {
        auto json = good();
        json.getDynamicObject()->removeProperty(name);
        EXPECT_NE(refusalOf(json), "") << name;
    }
    auto json = good();
    set(json["tempo"], "bpm", 0);
    EXPECT_NE(refusalOf(json), "");
}

TEST(AnalyzeResult, CuesAreOptionalAndAbsentMeansNone)
{
    const auto r = std::get<analyze::Result>(analyze::parse(good()));
    EXPECT_TRUE(r.cues.empty());
    EXPECT_FALSE(analyze::toJson(r).contains("cues"));
}

TEST(AnalyzeResult, CuesReadAndRoundTrip)
{
    auto json = good();
    set(json, "cues", juce::JSON::parse(R"([{"time": 61.2, "bar": 32, "kind": "cue", "confidence": 0.7},
                                            {"time": 76.5, "bar": 40, "kind": "cue", "confidence": 0.9}])"));
    const auto parsed = analyze::parse(json);
    ASSERT_TRUE(std::holds_alternative<analyze::Result>(parsed)) << std::get<juce::String>(parsed);
    const auto& r = std::get<analyze::Result>(parsed);
    ASSERT_EQ(r.cues.size(), 2u);
    EXPECT_EQ(r.cues[1].bar, 40);
    EXPECT_DOUBLE_EQ(r.cues[0].confidence, 0.7);
    EXPECT_EQ(std::get<analyze::Result>(analyze::parse(analyze::toJson(r))), r);
}

TEST(AnalyzeResult, BadCuesAreRefused)
{
    const char* bad[] = {
        R"([{"time": 76.5, "bar": 40, "kind": "cue", "confidence": 0.9}, {"time": 61.2, "bar": 32, "kind": "cue", "confidence": 0.7}])",
        R"([{"time": 61.2, "bar": 32.5, "kind": "cue", "confidence": 0.7}])",
        R"([{"time": 61.2, "bar": 32, "kind": "cue", "confidence": 1.7}])",
        R"([{"time": 61.2, "bar": 32, "kind": "marker", "confidence": 0.7}])",
        R"({"time": 61.2})"};
    for (const auto* cues : bad)
    {
        auto json = good();
        set(json, "cues", juce::JSON::parse(juce::String(cues)));
        EXPECT_TRUE(refusalOf(json).contains("cue")) << cues;
    }
}

TEST(AnalyzeResult, WarningsAndTheCueModelAreOptionalAndKept)
{
    const auto plain = std::get<analyze::Result>(analyze::parse(good()));
    EXPECT_TRUE(plain.warnings.isEmpty());
    EXPECT_FALSE(analyze::toJson(plain).contains("warnings"));

    auto json = good();
    set(json["analyzer"], "cues", "cue-detr");
    set(json, "warnings", juce::JSON::parse(R"(["the cue model failed: out of memory", "second"])"));
    const auto parsed = analyze::parse(json);
    ASSERT_TRUE(std::holds_alternative<analyze::Result>(parsed)) << std::get<juce::String>(parsed);
    const auto& r = std::get<analyze::Result>(parsed);
    EXPECT_EQ(r.analyzer.cues, "cue-detr");
    ASSERT_EQ(r.warnings.size(), 2);
    EXPECT_EQ(r.warnings[0], "the cue model failed: out of memory");
    EXPECT_EQ(std::get<analyze::Result>(analyze::parse(analyze::toJson(r))), r) << "the stored JSON keeps them";
}

TEST(AnalyzeResult, BadWarningsAreRefused)
{
    for (const auto* warnings : {R"("one")", R"([1])", R"([{"text": "x"}])"})
    {
        auto json = good();
        set(json, "warnings", juce::JSON::parse(juce::String(warnings)));
        EXPECT_TRUE(refusalOf(json).contains("warnings")) << warnings;
    }
}

TEST(AnalyzeResult, CompleteIsTrueWhenAbsentAndAGridWithoutEventsSaysFalse)
{
    const auto plain = std::get<analyze::Result>(analyze::parse(good()));
    EXPECT_TRUE(plain.complete);
    EXPECT_FALSE(analyze::toJson(plain).contains("complete")) << "a finished analysis is stored as before";

    auto json = good();
    set(json, "events", juce::Array<juce::var>());
    set(json, "complete", false);
    const auto parsed = analyze::parse(json);
    ASSERT_TRUE(std::holds_alternative<analyze::Result>(parsed)) << std::get<juce::String>(parsed);
    const auto& grid = std::get<analyze::Result>(parsed);
    EXPECT_FALSE(grid.complete);
    EXPECT_FALSE(grid == plain);
    EXPECT_EQ(std::get<analyze::Result>(analyze::parse(analyze::toJson(grid))), grid) << "the stored JSON keeps it";

    set(json, "complete", "no");
    EXPECT_TRUE(refusalOf(json).contains("complete"));
}

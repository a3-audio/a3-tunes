// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "AnalyzeResult.h"

#include <cmath>
#include <map>
#include <optional>

namespace analyze
{
namespace
{
// Thrown inside parse and caught at its top: the one line that refuses the result.
struct Refusal
{
    juce::String why;
};

[[noreturn]] void refuse(const juce::String& why) { throw Refusal{why}; }

const juce::var& member(const juce::var& object, const char* name)
{
    if (auto* dynamic = object.getDynamicObject())
        if (dynamic->hasProperty(name))
            return dynamic->getProperty(name);
    refuse(juce::String("no ") + name);
}

bool isNumber(const juce::var& value) { return value.isInt() || value.isInt64() || value.isDouble(); }

double finiteNumber(const juce::var& value, const juce::String& what)
{
    if (!isNumber(value) || !std::isfinite((double) value))
        refuse(what + " is no finite number");
    return (double) value;
}

double unitNumber(const juce::var& value, const juce::String& what)
{
    const auto number = isNumber(value) ? (double) value : std::nan("");
    if (!std::isfinite(number) || number < 0.0 || number > 1.0)
        refuse(what + " is not a number in [0, 1]");
    return number;
}

// JSON has one number type: 32 and 32.0 are the same bar, 32.5 is none.
int barNumber(const juce::var& value, const juce::String& what)
{
    const auto number = isNumber(value) ? (double) value : std::nan("");
    if (!std::isfinite(number) || std::floor(number) != number || number < 0.0 || number > 1.0e6)
        refuse(what + " is no whole bar number >= 0");
    return (int) number;
}

juce::String text(const juce::var& object, const char* name, bool required)
{
    auto* dynamic = object.getDynamicObject();
    if (dynamic == nullptr || !dynamic->hasProperty(name))
    {
        if (required)
            refuse(juce::String("analyzer has no ") + name);
        return {};
    }
    const auto& value = dynamic->getProperty(name);
    if (!value.isString())
        refuse(juce::String("analyzer.") + name + " is no string");
    return value.toString();
}

std::vector<double> increasingTimes(const juce::var& value, const char* what)
{
    const auto* items = value.getArray();
    if (items == nullptr)
        refuse(juce::String(what) + " is no list");
    std::vector<double> times;
    for (const auto& item : *items)
    {
        const auto t = finiteNumber(item, what);
        if (t < 0.0 || (!times.empty() && t <= times.back()))
            refuse(juce::String(what) + " are not strictly increasing times >= 0");
        times.push_back(t);
    }
    return times;
}

const std::map<juce::String, EventKind>& kindsByName()
{
    static const std::map<juce::String, EventKind> kinds{
        {"build-up", EventKind::buildUp}, {"roll", EventKind::roll}, {"drop", EventKind::drop}, {"breakdown", EventKind::breakdown}};
    return kinds;
}

Event eventFrom(const juce::var& value, int index)
{
    const auto at = "event " + juce::String(index) + " ";
    if (!value.isObject())
        refuse(at + "is no object");
    const auto& kindValue = member(value, "kind");
    const auto kind = kindsByName().find(kindValue.toString());
    if (!kindValue.isString() || kind == kindsByName().end())
        refuse(at + "has an unknown kind '" + kindValue.toString() + "'");

    Event event;
    event.kind = kind->second;
    event.start = finiteNumber(member(value, "start"), at + "start");
    event.end = finiteNumber(member(value, "end"), at + "end");
    if (event.start < 0.0 || event.end < event.start)
        refuse(at + "runs backwards or before the track");
    event.startBar = barNumber(member(value, "start_bar"), at + "start_bar");
    event.endBar = barNumber(member(value, "end_bar"), at + "end_bar");
    if (event.endBar < event.startBar)
        refuse(at + "ends before its start bar");
    event.confidence = unitNumber(member(value, "confidence"), at + "confidence");
    if (auto* dynamic = value.getDynamicObject(); dynamic->hasProperty("evidence"))
        event.evidence = juce::JSON::parse(juce::JSON::toString(dynamic->getProperty("evidence"), true));
    return event;
}

std::vector<Event> eventsFrom(const juce::var& value)
{
    const auto* items = value.getArray();
    if (items == nullptr)
        refuse("events is no list");
    std::vector<Event> events;
    std::map<EventKind, double> lastEnd;
    for (int i = 0; i < items->size(); ++i)
    {
        auto event = eventFrom(items->getReference(i), i);
        if (!events.empty() && event.start < events.back().start)
            refuse("events are not sorted by start (event " + juce::String(i) + ")");
        if (const auto previous = lastEnd.find(event.kind); previous != lastEnd.end() && event.start < previous->second)
            refuse("event " + juce::String(i) + " overlaps the " + kindName(event.kind) + " before it");
        lastEnd[event.kind] = event.end;
        events.push_back(std::move(event));
    }
    return events;
}

Cue cueFrom(const juce::var& value, int index)
{
    const auto at = "cue " + juce::String(index) + " ";
    if (!value.isObject())
        refuse(at + "is no object");
    const auto& kind = member(value, "kind");
    if (!kind.isString() || kind.toString() != "cue")
        refuse(at + "has an unknown kind '" + kind.toString() + "'");
    Cue cue;
    cue.time = finiteNumber(member(value, "time"), at + "time");
    if (cue.time < 0.0)
        refuse(at + "lies before the track");
    cue.bar = barNumber(member(value, "bar"), at + "bar");
    cue.confidence = unitNumber(member(value, "confidence"), at + "confidence");
    return cue;
}

// Optional: a server before CUE-DETR sends none.
std::vector<Cue> cuesFrom(const juce::var& json)
{
    auto* dynamic = json.getDynamicObject();
    if (!dynamic->hasProperty("cues"))
        return {};
    const auto* items = dynamic->getProperty("cues").getArray();
    if (items == nullptr)
        refuse("cues is no list");
    std::vector<Cue> cues;
    for (int i = 0; i < items->size(); ++i)
    {
        const auto cue = cueFrom(items->getReference(i), i);
        if (!cues.empty() && cue.time < cues.back().time)
            refuse("cues are not sorted by time (cue " + juce::String(i) + ")");
        cues.push_back(cue);
    }
    return cues;
}

// Optional: a list of strings (a cue model that failed is only visible here).
juce::StringArray warningsFrom(const juce::var& json)
{
    auto* dynamic = json.getDynamicObject();
    if (!dynamic->hasProperty("warnings"))
        return {};
    const auto* items = dynamic->getProperty("warnings").getArray();
    if (items == nullptr)
        refuse("warnings is no list");
    juce::StringArray warnings;
    for (const auto& item : *items)
    {
        if (!item.isString())
            refuse("warnings holds something that is no string");
        warnings.add(item.toString());
    }
    return warnings;
}

bool completeFrom(const juce::var& json)
{
    auto* dynamic = json.getDynamicObject();
    if (!dynamic->hasProperty("complete"))
        return true;
    const auto& value = dynamic->getProperty("complete");
    if (!value.isBool())
        refuse("complete is no boolean");
    return (bool) value;
}

// Optional (API 1.2): kept as sent when an object; absent, null or anything else is none. Never a reason to refuse the
// result: the events stand without them, and their shape is checked where they are read (AnalyzeOnGrid.h).
juce::var curvesFrom(const juce::var& json)
{
    const auto& curves = json.getDynamicObject()->getProperty("curves");
    return curves.isObject() ? curves : juce::var();
}

Result resultFrom(const juce::var& json)
{
    if (!json.isObject())
        refuse("the answer is no JSON object");
    const auto& schema = member(json, "schema");
    if (!(schema.isInt() || schema.isInt64()) || (int) schema != schemaVersion)
        refuse("schema is " + juce::JSON::toString(schema, true) + ", this Tunes reads schema " + juce::String(schemaVersion));

    Result result;
    const auto& analyzer = member(json, "analyzer");
    if (!analyzer.isObject())
        refuse("analyzer is no object");
    result.analyzer.name = text(analyzer, "name", true);
    result.analyzer.version = text(analyzer, "version", true);
    result.analyzer.beats = text(analyzer, "beats", false);
    result.analyzer.events = text(analyzer, "events", false);
    result.analyzer.cues = text(analyzer, "cues", false);

    const auto& tempo = member(json, "tempo");
    result.bpm = finiteNumber(member(tempo, "bpm"), "tempo.bpm");
    if (result.bpm <= 0.0)
        refuse("tempo.bpm is not above 0");
    result.tempoConfidence = unitNumber(member(tempo, "confidence"), "tempo.confidence");

    result.beats = increasingTimes(member(json, "beats"), "beats");
    result.downbeats = increasingTimes(member(json, "downbeats"), "downbeats");
    result.events = eventsFrom(member(json, "events"));
    result.cues = cuesFrom(json);
    result.warnings = warningsFrom(json);
    result.complete = completeFrom(json);
    result.curves = curvesFrom(json);
    return result;
}

juce::var object(std::initializer_list<std::pair<const char*, juce::var>> fields)
{
    auto* made = new juce::DynamicObject();
    for (const auto& [name, value] : fields)
        made->setProperty(name, value);
    return juce::var(made);
}

juce::var timesVar(const std::vector<double>& times)
{
    juce::Array<juce::var> list;
    for (const auto t : times)
        list.add(t);
    return list;
}

juce::var eventVar(const Event& event)
{
    auto made = object({{"kind", kindName(event.kind)},
                        {"start", event.start},
                        {"end", event.end},
                        {"start_bar", event.startBar},
                        {"end_bar", event.endBar},
                        {"confidence", event.confidence}});
    if (!event.evidence.isVoid())
        made.getDynamicObject()->setProperty("evidence", event.evidence);
    return made;
}

bool sameJson(const juce::var& a, const juce::var& b)
{
    return juce::JSON::toString(a, true) == juce::JSON::toString(b, true);
}
} // namespace

const char* kindName(EventKind kind)
{
    switch (kind)
    {
        case EventKind::buildUp: return "build-up";
        case EventKind::roll: return "roll";
        case EventKind::drop: return "drop";
        case EventKind::breakdown: return "breakdown";
    }
    return "";
}

bool Event::operator==(const Event& o) const
{
    return kind == o.kind && start == o.start && end == o.end && startBar == o.startBar && endBar == o.endBar
           && confidence == o.confidence && sameJson(evidence, o.evidence);
}

bool Cue::operator==(const Cue& o) const { return time == o.time && bar == o.bar && confidence == o.confidence; }

bool Analyzer::operator==(const Analyzer& o) const
{
    return name == o.name && version == o.version && beats == o.beats && events == o.events && cues == o.cues;
}

bool Result::operator==(const Result& o) const
{
    return schema == o.schema && analyzer == o.analyzer && bpm == o.bpm && tempoConfidence == o.tempoConfidence
           && beats == o.beats && downbeats == o.downbeats && events == o.events && cues == o.cues && warnings == o.warnings
           && complete == o.complete && sameJson(curves, o.curves);
}

std::variant<Result, juce::String> parse(const juce::var& json)
{
    try
    {
        return resultFrom(json);
    }
    catch (const Refusal& refusal)
    {
        return "the analysis breaks schema " + juce::String(schemaVersion) + ": " + refusal.why;
    }
}

std::variant<Result, juce::String> parse(const juce::String& jsonText)
{
    juce::var json;
    if (juce::JSON::parse(jsonText, json).failed())
        return juce::String("the analysis is no JSON");
    return parse(json);
}

juce::var toVar(const Result& result)
{
    auto analyzer = object({{"name", result.analyzer.name}, {"version", result.analyzer.version}});
    if (result.analyzer.beats.isNotEmpty())
        analyzer.getDynamicObject()->setProperty("beats", result.analyzer.beats);
    if (result.analyzer.events.isNotEmpty())
        analyzer.getDynamicObject()->setProperty("events", result.analyzer.events);
    if (result.analyzer.cues.isNotEmpty())
        analyzer.getDynamicObject()->setProperty("cues", result.analyzer.cues);
    juce::Array<juce::var> events;
    for (const auto& event : result.events)
        events.add(eventVar(event));
    auto made = object({{"schema", result.schema},
                        {"analyzer", analyzer},
                        {"tempo", object({{"bpm", result.bpm}, {"confidence", result.tempoConfidence}})},
                        {"beats", timesVar(result.beats)},
                        {"downbeats", timesVar(result.downbeats)},
                        {"events", events}});
    if (!result.cues.empty())
    {
        juce::Array<juce::var> cues;
        for (const auto& cue : result.cues)
            cues.add(object({{"time", cue.time}, {"bar", cue.bar}, {"kind", "cue"}, {"confidence", cue.confidence}}));
        made.getDynamicObject()->setProperty("cues", cues);
    }
    if (!result.warnings.isEmpty())
    {
        juce::Array<juce::var> warnings;
        for (const auto& warning : result.warnings)
            warnings.add(warning);
        made.getDynamicObject()->setProperty("warnings", warnings);
    }
    if (!result.complete)
        made.getDynamicObject()->setProperty("complete", false);
    if (result.curves.isObject())
        made.getDynamicObject()->setProperty("curves", result.curves);
    return made;
}

juce::String toJson(const Result& result) { return juce::JSON::toString(toVar(result), true); }
} // namespace analyze

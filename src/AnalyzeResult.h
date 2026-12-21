// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
// The separation server's `analyze` answer, schema 1 (the contract agreed with a3-stem-separator): beats,
// downbeats and musical events (build-up, roll, drop, breakdown) of one track. Read strictly: a
// result that breaks a rule of the contract is refused whole, never half taken; unknown fields are
// ignored (a newer server may add some).
#pragma once

#include <juce_core/juce_core.h>

#include <variant>
#include <vector>

namespace analyze
{
constexpr int schemaVersion = 1;

enum class EventKind { buildUp, roll, drop, breakdown };

// "build-up", "roll", "drop", "breakdown": the contract's names.
const char* kindName(EventKind);

struct Event
{
    EventKind kind = EventKind::drop;
    double start = 0, end = 0;  // seconds from the track's start
    // The server's index into its own downbeats, which are no regular bar grid: never read for a decision.
    // AnalyzeOnGrid.h puts the times on the set's grid instead.
    int startBar = 0, endBar = 0;
    double confidence = 0;      // 0..1
    juce::var evidence;         // free-form numbers for debugging; never read by Tunes' logic

    bool operator==(const Event& other) const;
};

// A point a DJ would set a hot cue on (a phrase start, a drop). ANALYZE puts it on a free pad only, never over
// a cue the set holds (AnalyzeCues.h).
struct Cue
{
    double time = 0;      // seconds from the track's start
    int bar = 0;          // the server's downbeat index, as Event::startBar: never read for a decision
    double confidence = 0; // 0..1

    bool operator==(const Cue& other) const;
};

struct Analyzer
{
    juce::String name, version, beats, events, cues; // beats, events, cues: optional (the models' labels)
    bool operator==(const Analyzer& other) const;
};

struct Result
{
    int schema = schemaVersion;
    Analyzer analyzer;
    double bpm = 0, tempoConfidence = 0;
    std::vector<double> beats, downbeats; // seconds, strictly increasing
    std::vector<Event> events;            // sorted by start
    std::vector<Cue> cues;                // optional in the JSON (absent = none); sorted by time
    juce::StringArray warnings;           // optional (absent = none): e.g. a cue model that failed, the only trace of it
    // false only for the grid of a prepare job that still runs (API 1.2): no events yet, the rest final. Absent = true.
    bool complete = true;
    // API 1.2: per-beat curves of the stems, kept as the server sent them (void: none, as from a mix or before 1.2) so the
    // stored analysis keeps them; read for the rules by AnalyzeOnGrid.h's centroidsOnSetGrid, which checks their shape.
    juce::var curves;

    bool operator==(const Result& other) const;
    bool operator!=(const Result& other) const { return !(*this == other); }
};

// The result, or why it is refused (one English line).
std::variant<Result, juce::String> parse(const juce::var& json);
std::variant<Result, juce::String> parse(const juce::String& jsonText);

// The contract's shape; parse(toVar(r)) == r for every result parse accepts.
juce::var toVar(const Result&);
juce::String toJson(const Result&);
} // namespace analyze

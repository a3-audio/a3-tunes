// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "AnalyzeCues.h"
#include "CueRoles.h"

#include "AnalyzeOnGrid.h"

#include <algorithm>
#include <cmath>
#include <optional>

namespace analyzecues
{
namespace
{
// Lower comes first when pads run short: the start, drops, then phrase starts, then breakdowns, then build-ups.
enum class Rank { start, drop, phrase, breakdown, buildUp };

struct Candidate
{
    double bar = 0; // on the set's grid: whole, but the start's on a beat
    double confidence = 0;
    Rank rank = Rank::phrase;
    const char* name = "PHRASE";
};

// A sound this close after a beat (in beats) counts as on it: the grid's own rounding is no beat early.
constexpr double onTheBeat = 1e-6;

std::optional<double> barLineOf(double seconds, const Context& context)
{
    const auto bar = analyze::barLineOnGrid(seconds, context.grid, context.beatsPerBar,
                                            context.grid.beatsAt(context.lengthSeconds));
    return bar ? std::optional<double>(*bar) : std::nullopt;
}

double secondsOf(double bar, const Context& context)
{
    return context.grid.firstBeat + bar * context.beatsPerBar * context.grid.beatLength();
}

double barOf(double seconds, const Context& context)
{
    return context.grid.beatsAt(seconds) / context.beatsPerBar;
}

Candidate fromEvent(const analyze::Event& event, double bar)
{
    switch (event.kind)
    {
        case analyze::EventKind::drop: return {bar, event.confidence, Rank::drop, "DROP"};
        case analyze::EventKind::breakdown: return {bar, event.confidence, Rank::breakdown, "BREAK"};
        case analyze::EventKind::buildUp: return {bar, event.confidence, Rank::buildUp, "BUILD"};
        case analyze::EventKind::roll: break;
    }
    return {bar, event.confidence, Rank::phrase, "PHRASE"};
}

bool countsAsCue(const analyze::Event& event)
{
    return event.kind != analyze::EventKind::roll && event.confidence >= minConfidence;
}

// The server's cues, each named after a counted event that starts on its bar (a drop's cue says DROP).
std::vector<Candidate> fromServerCues(const analyze::Result& analysis, const Context& context)
{
    std::vector<Candidate> found;
    for (const auto& cue : analysis.cues)
    {
        if (cue.confidence < minConfidence)
            continue;
        const auto bar = (double) cue.bar;
        Candidate candidate{bar, cue.confidence, Rank::phrase, "PHRASE"};
        for (const auto& event : analysis.events)
            if (countsAsCue(event) && event.startBar == cue.bar)
            {
                const auto named = fromEvent(event, bar);
                candidate.rank = named.rank;
                candidate.name = named.name;
                break;
            }
        found.push_back(candidate);
    }
    return found;
}

// Without server cues: the first downbeat (the intro's start) and the start of every counted event.
std::vector<Candidate> fromEvents(const analyze::Result& analysis, const Context& context)
{
    std::vector<Candidate> found;
    const auto firstDownbeat = analysis.downbeats.empty() ? context.grid.firstBeat : analysis.downbeats.front();
    if (const auto bar = barLineOf(firstDownbeat, context))
        found.push_back({*bar, 1.0, Rank::phrase, "INTRO"});
    for (const auto& event : analysis.events)
        if (countsAsCue(event))
            found.push_back(fromEvent(event, (double) event.startBar));
    return found;
}

bool isPad(const a3t::Cue& cue)
{
    return cue.kind == a3t::Cue::Kind::hot && cue.slot >= 0 && cue.slot < pads;
}

// The beat at or before the first sound (a sound right on a beat gets that beat), as a bar.
std::optional<Candidate> startOf(const Context& context)
{
    if (!context.firstSoundSeconds)
        return std::nullopt;
    const auto beat = std::floor(context.grid.beatsAt(*context.firstSoundSeconds) + onTheBeat);
    return Candidate{beat / context.beatsPerBar, 1.0, Rank::start, "INTRO"};
}
} // namespace

// How ANALYZE chooses hot cues, in this one place:
//   - The first is an INTRO: on the grid's beat at or before the set's first sound (firstSoundSeconds), not on a
//     bar line, never before the track; it comes before every other kind. It keeps out the candidates before it (in
//     the silence) and within a bar after it (the same place), and no other: the 8-bar spread below is among the others.
//   - Candidates are the server's `cues` when it sent any (named DROP, BREAK or BUILD after a counted event
//     starting on the same bar, else PHRASE); without them the first downbeat (INTRO) and the start of each
//     drop (DROP), breakdown (BREAK) and build-up (BUILD). Rolls are fills, never a cue. Only what the
//     contract counts (confidence >= 0.5).
//   - Each lands on the set's own nearest bar line (the grid the deck quantises to, not the server's beats),
//     inside the track.
//   - The set's cues are never moved, renamed or replaced: only the pads A to H that hold no hot cue are
//     filled, and nothing lands within 4 bars of a cue the set holds (it would be the same place twice).
//   - When there are more candidates than free pads, drops come first, then phrase starts (INTRO, PHRASE),
//     then breakdowns, then build-ups; within one kind the surer one, then the earlier one. Taken in that
//     order, a candidate within 8 bars of one already taken is left out, so the cues spread over the track.
//   - The chosen ones are put in time order onto the free pads from the lowest up.
std::vector<a3t::Cue> suggest(const analyze::Result& analysis, const std::vector<a3t::Cue>& existing,
                              const Context& context)
{
    if (!context.grid.isValid() || context.beatsPerBar <= 0)
        return {};
    std::vector<int> freePads;
    for (int pad = 0; pad < pads; ++pad)
        if (std::none_of(existing.begin(), existing.end(),
                         [pad](const a3t::Cue& cue) { return isPad(cue) && cue.slot == pad; }))
            freePads.push_back(pad);

    // Bars from the times on the set's grid, never the server's numbers; what lies outside the track is gone.
    const auto onGrid = analyze::onSetGrid(analysis, context.grid, context.beatsPerBar,
                                           context.grid.beatsAt(context.lengthSeconds));
    auto candidates = analysis.cues.empty() ? fromEvents(onGrid, context) : fromServerCues(onGrid, context);
    // The first sound's INTRO comes first: what lies before it is silence, what lies within a bar after it the same place.
    const auto start = startOf(context);
    if (start)
    {
        candidates.erase(std::remove_if(candidates.begin(), candidates.end(),
                                        [&](const Candidate& c) { return c.bar < start->bar + 1.0; }),
                         candidates.end());
        candidates.push_back(*start);
    }
    std::stable_sort(candidates.begin(), candidates.end(), [](const Candidate& a, const Candidate& b) {
        if (a.rank != b.rank)
            return a.rank < b.rank;
        if (a.confidence != b.confidence)
            return a.confidence > b.confidence;
        return a.bar < b.bar;
    });

    std::vector<Candidate> chosen;
    for (const auto& candidate : candidates)
    {
        if (chosen.size() >= freePads.size())
            break;
        const auto nearHeld = std::any_of(existing.begin(), existing.end(), [&](const a3t::Cue& cue) {
            return std::abs(barOf(cue.time, context) - candidate.bar) < duplicateBars;
        });
        const auto nearChosen = std::any_of(chosen.begin(), chosen.end(), [&](const Candidate& taken) {
            return taken.rank != Rank::start && std::abs(taken.bar - candidate.bar) < spreadBars;
        });
        if (!nearHeld && !nearChosen)
            chosen.push_back(candidate);
    }
    std::sort(chosen.begin(), chosen.end(), [](const Candidate& a, const Candidate& b) { return a.bar < b.bar; });

    std::vector<a3t::Cue> cues;
    for (size_t i = 0; i < chosen.size(); ++i)
    {
        a3t::Cue cue;
        cue.kind = a3t::Cue::Kind::hot;
        cue.slot = freePads[i];
        cue.time = std::max(0.0, secondsOf(chosen[i].bar, context)); // the start's beat may lie before the track
        cue.name = chosen[i].name;
        cue.colour = cueroles::colourText(cueroles::roleOfName(cue.name)); // its role's colour, written so a deck shows the same
        cues.push_back(cue);
    }
    return cues;
}

std::optional<double> firstSoundSeconds(const a3t::Waveform& waveform)
{
    const auto columns = waveform.columns();
    if (waveform.tracks <= 0 || waveform.columnsPerSecond <= 0 || columns <= 0)
        return std::nullopt;
    std::optional<int> first;
    for (int track = 0; track < waveform.tracks; ++track)
    {
        const auto* peaks = waveform.peaks.data() + (size_t)(2 * track * columns);
        for (int column = 0; column < first.value_or(columns); ++column)
            if (std::abs((int)peaks[2 * column]) >= audiblePeak || std::abs((int)peaks[2 * column + 1]) >= audiblePeak)
            {
                first = column;
                break;
            }
    }
    if (!first)
        return std::nullopt;
    return (double)*first / waveform.columnsPerSecond;
}
} // namespace analyzecues

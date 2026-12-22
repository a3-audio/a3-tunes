// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
// What ANALYZE does to a set after its analysis was stored (AnalyzeStore.h), so the set comes back newly
// analysed with its 3D events and hot cues:
//   1. its 3D events made again by rules v5: `a3tunes events --rules v5 --replace --only <set>`'s own code
//      (eventsbatch::prepareA3mkvFile), so hand events stay and only prepared shots are redone;
//   2. hot cues from the analysis on the pads it leaves free (analyzecues::suggest, which decides where);
//   3. its metadata looked up and its empty fields filled, Discogs styles of the TAGS vocabulary set as tags
//      (EnrichSet.h): into the file, as LOOK UP's SAVE and `a3tunes enrich --apply` write. Its failure fails
//      nothing: the set keeps the rest and the result notes "not enriched: <reason>"; with no Discogs token set
//      the step is skipped without a line, and the caller says enrichset::noTokenHint once a run.
//   4. its musical key, found locally from the original (AnalyzeKey.h; libKeyFinder) while the server analyses, written
//      into the file after the analysis is stored. A key the set holds stays; a failure is a note, never a failed chain.
// Both go into the file itself when the rig keeps no sidecar beside it (fold::writeInto: lock, stamp, way back,
// rewrite, read back), so a copied set carries them, and no sidecar is made. With a rig sidecar, or while the set is
// in use in Tunes (Server::inUse), they go into the sidecar and the file is not touched. A damaged, newer or foreign
// sidecar is left alone and the set gets neither.
//
// analyzeAndFinish is the whole ANALYZE of one set, the one implementation the library's ANALYZE (AnalyzeJob),
// `a3tunes prepare` after its write and the GUI's drop queue all run: `a3tunes analyze`'s own path
// (analyzeLibrary), then finishSet on a set it analysed.
#pragma once

#include "AnalyzeKey.h"
#include "EnrichSet.h"
#include "SeparationServer.h"

#include <juce_core/juce_core.h>

#include <functional>
#include <iosfwd>
#include <optional>

namespace analyzefinish
{
struct Finished
{
    bool eventsRenewed = false; // rules v5 ran (wrote, or found the events already so)
    int cuesSet = 0;
    juce::String eventsLine; // the events command's line for the set
    juce::String cuesLine;   // "hot cues: 2 set (INTRO, DROP)", or why none
};

// inUse: the set is open in Tunes or on a deck: its sidecar, never the file.
Finished finishSet(const juce::File& a3mkv, const std::function<bool()>& cancelled, bool inUse = false);

// Step 1 alone: the set's 3D events made again by rules v5 (the one upload's stage 2, whose hot cues were set in
// stage 1). Whether it ran (eventsbatch's group "done") and the events command's line for the set.
std::pair<bool, juce::String> renewEvents(const juce::File& a3mkv, const std::function<bool()>& cancelled,
                                          bool inUse = false);

// What a set with its four stems and a stored analysis still lacks: its final analysis (only the prepare job's grid,
// "complete": false, is stored: a one upload stopped after the stems went in), else any 3D event (neither in the file
// nor in its sidecar: stopped before rules v5 ran). nothing for every other set: one without an analysis is ANALYZE's
// to analyse anyway, one without stems the drop's to add them to.
enum class Missing { nothing, finalAnalysis, events };
Missing missingOf(const juce::File& a3mkv);

// The 3D-events check every set ANALYZE (and `a3tunes analyze`) visits gets, whatever else it skips: a set that plays
// any 3D event (its sidecar's, else its own) is not touched; one with its four stems and a grid but no event gets them
// by rules v5 (renewEvents; with no event there is no hand event to lose); its hot cues are not touched.
struct EventsCheck
{
    enum class State { present, added, noneToMake, notMade, noStems, noGrid };
    State state = State::present;
    juce::String line; // the events command's line for the set, when rules v5 ran

    // "events added"; else "skipped, " (when `skipped`) and "events present", "no stems, no 3D events",
    // "no grid, no 3D events", "no 3D events to make (<line>)" or "events not made: <line>".
    juce::String status(bool skipped) const;
};
EventsCheck checkEvents(const juce::File& a3mkv, const std::function<bool()>& cancelled, bool inUse = false);

// Where the analyze job finds its server: as `a3tunes analyze` reads it.
struct Server
{
    juce::String endpoint;             // as typed (prepare's --endpoint); empty = the stored one
    juce::StringPairArray environment; // A3SEP_TOKEN
    juce::File home;
    SeparationClientFactory makeClient; // empty: the real client over libcurl
    enrichset::Place enrich;            // the last step; off unless the caller turns it on
    analyzekey::Place key;              // the key step, beside the server's job; off unless the caller turns it on
    // A set open in Tunes or on a deck: its events and cues go into its sidecar, never into the file. Empty: none is.
    std::function<bool(const juce::File&)> inUse;
};

struct Analysed
{
    bool ok = false;      // analysed now and finished, or skipped
    bool skipped = false; // held an analysis already (and not forced): nothing asked; only missing 3D events made
    bool stopped = false; // `cancelled` said so
    bool serverUnusable = false; // the server could not be used at all: the next set would hear the same
    std::optional<EventsCheck> events; // skipped: the 3D-events check's outcome
    // The set's status in a word or two: "events added", "skipped, events present", "skipped, no stems, no 3D events",
    // "analysed", "not analysed: <problem>".
    juce::String status() const;
    Finished finished;    // when analysed now
    enrichset::Enriched enriched; // when analysed now: the last step's outcome (ran = false when it was off)
    analyzekey::Keyed keyed;      // when analysed now: the key step's outcome (ran = false when it was off or the set had one)
    juce::String problem; // !ok: why, in the analyze command's words without its prefix
};

// A set missingOf calls finalAnalysis is analysed again as if forced. A set the command skips gets checkEvents, and its
// status ("x.a3mkv: events added", "x.a3mkv: skipped, events present", ...) goes to `out`.
// The analyze command on one set (its lines to `out`, its errors to `err`), then, if it analysed the set,
// finishSet ("3D events: ..." and the cues line to `out`), then the enrich step when server.enrich is on (its line,
// "x.a3mkv: metadata: ..." or "x.a3mkv: not enriched: ...", to `out`). onStage hears "analyze", "finish", then
// "enrich".
Analysed analyzeAndFinish(const juce::File& a3mkv, const Server&, bool force, const std::function<bool()>& cancelled,
                          const std::function<void(const juce::String& stage)>& onStage, std::ostream& out,
                          std::ostream& err);

// "failed  /path/x.a3mkv  (why)" -> "x.a3mkv: why": a file's line of the analyze command in plain words.
juce::String plainFileLine(const juce::String& line);
} // namespace analyzefinish

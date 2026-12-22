// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "Options.h"

#include "PrepareEvents.h"

#include <a3t/Sidecar.h>

#include <functional>
#include <iosfwd>

// `a3tunes events <library>`: StemDeck's `stemdeck-prepare-events <library>` in C++. Every set of a
// library gets its prepared events, one set at a time, by a3-analysis' rules:
//   - loose stems: their .a3events.json beside the first stem (prepareevents::prepareSet,
//     the Python's rules: damaged or newer files left alone, a file with events kept unless --replace,
//     hand events always kept, a replace that leaves no event deletes the file);
//   - an .a3mkv: the same rules on the events it plays (its sidecar's, else its own), written into its
//     sidecar beside it (a3t::sidecarFileFor), never into the file itself, as StemDeck keeps the rig's
//     changes. The stems' levels the rules measure go into the file itself afterwards (its levels.json,
//     LevelsInFile.h), never beside it, so the next run reads them there. Every event that is not a prepared shot (hand shots, positions, widths) is kept, and so
//     is every other section of the sidecar. A damaged or newer .a3mkv or sidecar, a sidecar of another
//     track, or a v1 events file under the sidecar's name is left alone.
// Writes are atomic (a temporary, then a rename), and an interrupt is asked between the sets, between
// the steps and while measuring: a set is written whole or not at all.
namespace eventsbatch
{
enum class Outcome
{
    // done: the set's events are what the rules say
    wrote, removed, wouldWrite, unchanged, nothingToPrepare,
    // skipped: left as it is, on purpose
    kept, noStems, noGrid, damaged, newer, notItsSidecar,
    // failed: it should have been prepared and was not
    noAnalysis, noLength, writeFailed, interrupted
};

enum class Group { done, skipped, failed };
Group groupOf(Outcome);
// The words the summary counts an outcome under ("wrote", "kept", "no grid", ...).
const char* reasonOf(Outcome);

struct SetResult
{
    Outcome outcome = Outcome::nothingToPrepare;
    juce::String line; // what is printed for the set, one line
};

// One .a3mkv set, through its sidecar.
// analysisRules: rules v5 (EventRulesV5.h) over options.rules where the file stores an analysis.
SetResult prepareA3mkvSet(const StemSet&, const std::optional<BeatGrid>&, const prepareevents::Options&,
                          juce::AudioFormatManager&, const prepareevents::Progress&, bool analysisRules = false);

// One .a3mkv file by itself, as `a3tunes events --only <it>` visits it in its folder: its grid its own
// (or its sidecar's). A file that is no five-track .a3mkv is a damaged set.
SetResult prepareA3mkvFile(const juce::File&, const prepareevents::Options&, juce::AudioFormatManager&,
                           const prepareevents::Progress&, bool analysisRules = false);

// Why the sidecar `found` beside `track` is not a run's to write; empty when it is (or there is none yet).
juce::String whySidecarIsLeftAlone(const a3t::LoadedSidecar& found, const a3t::A3tData& track);
// The sidecar a run writes over `found`: as found (a new one based on `track` when there was none).
a3t::Sidecar sidecarToWrite(const a3t::LoadedSidecar& found, const a3t::A3tData& track);

// One set of any kind, its grid as the library shows it (prepareevents::gridFor).
// Loose stems have nowhere to keep an analysis: analysisRules changes nothing for them.
SetResult prepareLibrarySet(const StemSet&, const AnalysisCache&, LibraryGrids&, const prepareevents::Options&,
                            juce::AudioFormatManager&, const prepareevents::Progress&, bool analysisRules = false);
} // namespace eventsbatch

// The command: a line a set, then a summary line. 0 when no set failed; 2 when any failed, the run
// was interrupted, or the library cannot be used. `cancelled` is polled between and inside the sets.
int prepareLibraryEvents(const EventsOptions&, const std::function<bool()>& cancelled, std::ostream& out,
                         std::ostream& err);

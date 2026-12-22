// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "EventsBatch.h"

#include "A3mkvStemSet.h"
#include "AnalyzeStore.h"
#include "EventRulesV5.h"
#include "EventSaveTarget.h"
#include "FoldSidecar.h"
#include "LevelsInFile.h"

#include <StemEventsFile.h>

#include <a3t/Reader.h>
#include <a3t/Sidecar.h>

#include <algorithm>
#include <map>
#include <ostream>

namespace eventsbatch
{
namespace
{
using prepareevents::Verdict;

constexpr Outcome allOutcomes[] = {Outcome::wrote,    Outcome::removed,    Outcome::wouldWrite, Outcome::unchanged,
                                   Outcome::nothingToPrepare, Outcome::kept, Outcome::noStems, Outcome::noGrid,
                                   Outcome::damaged,  Outcome::newer,      Outcome::notItsSidecar, Outcome::inUse,
                                   Outcome::noEventsFile,
                                   Outcome::noAnalysis, Outcome::noLength, Outcome::writeFailed, Outcome::interrupted};

Outcome outcomeOf(Verdict verdict)
{
    switch (verdict)
    {
        case Verdict::wrote: return Outcome::wrote;
        case Verdict::removed: return Outcome::removed;
        case Verdict::wouldWrite: return Outcome::wouldWrite;
        case Verdict::unchanged: return Outcome::unchanged;
        case Verdict::kept: return Outcome::kept;
        case Verdict::nothingToPrepare: return Outcome::nothingToPrepare;
        case Verdict::skippedNoStems: return Outcome::noStems;
        case Verdict::skippedNoGrid: return Outcome::noGrid;
        case Verdict::skippedNoLength: return Outcome::noLength;
        case Verdict::skippedDamaged: return Outcome::damaged;
        case Verdict::skippedNewer: return Outcome::newer;
        case Verdict::skippedNoAnalysis: return Outcome::noAnalysis;
        case Verdict::aborted: return Outcome::interrupted;
        case Verdict::writeFailed: return Outcome::writeFailed;
        // Neither is a library set's verdict (an .a3mkv goes through its sidecar here); should one ever
        // come, it counts as a failure rather than pass unseen.
        case Verdict::ready:
        case Verdict::skippedA3mkv: return Outcome::writeFailed;
    }
    return Outcome::writeFailed;
}

bool aborted(const prepareevents::Progress& progress)
{
    return progress.shouldAbort && progress.shouldAbort();
}

SetResult abortedSet(const StemSet& set)
{
    return {Outcome::interrupted, set.name + ": aborted, nothing written"};
}

SetResult skippedSet(Outcome outcome, const StemSet& set, const juce::String& why)
{
    return {outcome, "skipped " + set.name + ": " + why};
}

juce::String counted(int kept, int prepared, const char* keptWord)
{
    return "(" + juce::String(kept) + " hand" + keptWord + ", " + juce::String(prepared) + " prepared)";
}

// What a replace redoes: the rules' own shots and, since rules v5 places stems (round 2), their positions, as long as
// nobody has rated them. A thumbs-up keeps one like a hand event.
bool isPrepared(const a3t::Event& event)
{
    const bool rulesKind = event.type == a3t::EventType::shot || event.type == a3t::EventType::setpos
                           || event.type == a3t::EventType::resetpos;
    return rulesKind && event.origin == a3t::Origin::prepared && !event.good;
}

std::vector<a3t::Event> sortedEvents(std::vector<a3t::Event> events)
{
    a3t::sortEvents(events);
    return events;
}

// What the run writes over the sidecar it found: only the events section changes. Equal to the file's
// own events, the section goes, so the sidecar says nothing about events (and, then empty, goes too).
a3t::Sidecar nextSidecar(const a3t::LoadedSidecar& found, const a3t::A3tData& track,
                         const std::vector<a3t::Event>& events, const std::vector<a3t::Event>& ownEvents)
{
    auto next = sidecarToWrite(found, track);
    if (events == ownEvents)
        next.events.reset();
    else
        next.events = events;
    return next;
}

// The events into the .a3mkv itself, by the fold's route (fold::writeInto: lock, stamp, way back, read back), and the
// levels measured for them in the same rewrite.
SetResult writtenIntoFile(const StemSet& set, const SaveBase& base, const std::vector<a3t::Event>& events,
                          const juce::String& counts, levelsinfile::Deferred* levels)
{
    std::optional<juce::String> document;
    if (levels)
        document = levels->forTheEventsWrite();
    const auto written = fold::writeInto(
        base, [&events](a3t::A3tData& data, int revision) { return setwrite::putEvents(data, events, revision); }, {},
        document);
    if (written.kind != fold::Kind::written)
        return skippedSet(Outcome::writeFailed, set, written.text);
    if (document)
        levels->storedWithTheWrite();
    return {Outcome::wrote, set.name + ": wrote " + base.file.getFileName() + " " + counts};
}
} // namespace

bool writesIntoFile(const std::optional<SaveBase>& base, bool inUse)
{
    return !inUse && base && base->sidecar.state == RigSidecar::State::none;
}

juce::String whySidecarIsLeftAlone(const a3t::LoadedSidecar& sidecar, const a3t::A3tData& track)
{
    switch (sidecar.status)
    {
        case a3t::Status::none: return {};
        case a3t::Status::damaged: return "damaged sidecar";
        case a3t::Status::newer: return "newer sidecar";
        case a3t::Status::ok: break;
    }
    // A v1 file names no track: it may be a loose set's of the same name (TrackEvents::siblingOwning),
    // and it holds shots only, so a rewrite would decide whose it is. The DJ's to sort out.
    if (sidecar.sidecar.basedOnUuid.isEmpty())
        return "a v1 events file has the sidecar's name";
    if (!a3t::belongsTo(sidecar.sidecar, track))
        return "sidecar of another track";
    return {};
}

a3t::Sidecar sidecarToWrite(const a3t::LoadedSidecar& found, const a3t::A3tData& track)
{
    auto next = found.status == a3t::Status::ok ? found.sidecar : a3t::Sidecar{};
    next.version = a3t::sidecarVersion;
    if (next.basedOnUuid.isEmpty())
    {
        next.basedOnUuid = track.uuid;
        next.basedOnRevision = track.revision;
    }
    return next;
}

Group groupOf(Outcome outcome)
{
    switch (outcome)
    {
        case Outcome::wrote:
        case Outcome::removed:
        case Outcome::wouldWrite:
        case Outcome::unchanged:
        case Outcome::nothingToPrepare: return Group::done;
        case Outcome::kept:
        case Outcome::noStems:
        case Outcome::noGrid:
        case Outcome::damaged:
        case Outcome::newer:
        case Outcome::notItsSidecar:
        case Outcome::inUse:
        case Outcome::noEventsFile: return Group::skipped;
        case Outcome::noAnalysis:
        case Outcome::noLength:
        case Outcome::writeFailed:
        case Outcome::interrupted: return Group::failed;
    }
    return Group::failed;
}

const char* reasonOf(Outcome outcome)
{
    switch (outcome)
    {
        case Outcome::wrote: return "wrote";
        case Outcome::removed: return "removed";
        case Outcome::wouldWrite: return "would write";
        case Outcome::unchanged: return "unchanged";
        case Outcome::nothingToPrepare: return "nothing to prepare";
        case Outcome::kept: return "kept";
        case Outcome::noStems: return "no stems";
        case Outcome::noGrid: return "no grid";
        case Outcome::damaged: return "damaged";
        case Outcome::newer: return "newer";
        case Outcome::notItsSidecar: return "not its sidecar";
        case Outcome::inUse: return "in use";
        case Outcome::noEventsFile: return "no events file";
        case Outcome::noAnalysis: return "no analysis";
        case Outcome::noLength: return "no length";
        case Outcome::writeFailed: return "write failed";
        case Outcome::interrupted: return "interrupted";
    }
    return "";
}

SetResult prepareA3mkvSet(const StemSet& set, const std::optional<BeatGrid>& grid, const prepareevents::Options& options,
                          juce::AudioFormatManager& formats, const prepareevents::Progress& progress, bool analysisRules,
                          bool inUse, levelsinfile::Deferred* levels)
{
    if (aborted(progress))
        return abortedSet(set);
    const auto file = set.firstFile();
    // Taken before the file is read, so a write by another meanwhile refuses the write into it.
    const auto base = fold::baseOf(file);
    const auto own = a3t::openTrack(file);
    if (own.status == a3t::Status::newer)
        return skippedSet(Outcome::newer, set, "newer .a3mkv, left alone");
    if (own.status != a3t::Status::ok)
        return skippedSet(Outcome::damaged, set, "damaged .a3mkv, left alone");
    if (!grid || !grid->isValid())
        return skippedSet(Outcome::noGrid, set, "no grid (none in the .a3mkv or its sidecar)");
    if (!(prepareevents::trackSeconds(set, formats) > 0.0))
        return skippedSet(Outcome::noLength, set, "length not readable");

    const auto applied = a3t::openTrackWithSidecar(file).appliedSidecar;
    const auto sidecarFile = applied != juce::File() ? applied : a3t::sidecarFileFor(file);
    const auto fileName = sidecarFile.getFileName();
    const auto sidecar = a3t::loadSidecar(sidecarFile);
    if (const auto why = whySidecarIsLeftAlone(sidecar, own.data); why.isNotEmpty())
    {
        const auto outcome = sidecar.status == a3t::Status::damaged ? Outcome::damaged
                             : sidecar.status == a3t::Status::newer ? Outcome::newer
                                                                    : Outcome::notItsSidecar;
        return skippedSet(outcome, set, why + ", left alone (" + fileName + ")");
    }

    // No rig sidecar: the file itself, so a copied set carries its events. With one, the rig keeps its changes there.
    // In use without one: no file is made beside the set in the library, the set waits for a later run.
    const bool intoFile = sidecar.status == a3t::Status::none && writesIntoFile(base, inUse);
    if (sidecar.status == a3t::Status::none && !intoFile)
        return skippedSet(Outcome::inUse, set, inUse ? juce::String("open on a deck, left for later")
                                                     : juce::String("does not read as it did, left for later"));
    const auto target = intoFile ? file.getFileName() : fileName;

    const auto ownEvents = sortedEvents(own.data.events);
    const auto current = sidecar.status == a3t::Status::ok && sidecar.sidecar.events ? sortedEvents(*sidecar.sidecar.events)
                                                                                      : ownEvents;
    if (!current.empty() && !options.replace)
        return {Outcome::kept, "kept: " + set.name + " already has events; use --replace to redo the prepared ones"};

    std::vector<a3t::Event> events;
    std::vector<eventrules::KeptSlot> handSlots;
    for (const auto& e : current)
    {
        if (isPrepared(e))
            continue;
        events.push_back(e);
        if (e.type == a3t::EventType::shot)
            handSlots.push_back({e.stem, e.beat});
    }
    const auto kept = (int)events.size();

    const auto seedName = prepareevents::seedNameFor(file);
    const auto prepared = prepareevents::prepareShots(set, grid, seedName, handSlots, options, formats, progress);
    if (prepared.verdict != Verdict::ready)
        return {outcomeOf(prepared.verdict), prepared.message};

    std::vector<a3t::Event> preparedShots;
    for (const auto& shot : prepared.shots)
        preparedShots.push_back(prepareevents::toA3tEvent(shot));
    if (analysisRules)
        if (const auto analysis = analyzestore::read(own.data))
        {
            rulesv5::Context context;
            context.grid = *grid;
            context.lengthBeats = grid->beatsAt(prepareevents::trackSeconds(set, formats));
            context.seedName = seedName;
            context.handSlots = handSlots;
            context.hand = events;
            context.bars = prepared.bars ? &*prepared.bars : nullptr;
            preparedShots = rulesv5::apply(std::move(preparedShots), *analysis, context);
        }

    // The cap holds every kind: positions and widths take room too. The shots come in time order, so
    // the earliest stay, as the rules' own cap keeps them.
    const auto room = std::max(0, a3t::maxEvents - kept);
    const auto shots = std::min(room, (int)preparedShots.size());
    for (int i = 0; i < shots; ++i)
        events.push_back(preparedShots[(size_t)i]);
    a3t::sortEvents(events);

    if (shots == 0 && current.empty())
        return {Outcome::nothingToPrepare, set.name + ": nothing to prepare"};
    if (events == current)
        return {Outcome::unchanged, set.name + ": unchanged " + counted(kept, shots, "")};
    if (const auto checked = eventsave::prepare(events); !checked.problem.empty())
        return skippedSet(Outcome::writeFailed, set, "cannot write " + target + ": " + juce::String(checked.problem));
    if (options.dryRun)
        return {Outcome::wouldWrite, set.name + ": would write " + target + " " + counted(kept, shots, " kept")};
    if (aborted(progress))
        return abortedSet(set);

    if (progress.onStage)
        progress.onStage(prepareevents::Stage::write);
    if (intoFile)
        return writtenIntoFile(set, *base, events, counted(kept, shots, " kept"), levels);
    if (!a3t::saveSidecar(sidecarFile, nextSidecar(sidecar, own.data, events, ownEvents)))
        return skippedSet(Outcome::writeFailed, set, "cannot write " + fileName);
    const bool removed = !sidecarFile.existsAsFile();
    return {removed ? Outcome::removed : Outcome::wrote,
            set.name + (removed ? ": removed " : ": wrote ") + fileName + " " + counted(kept, shots, " kept")};
}

namespace
{
// An .a3mkv's events, then the levels its rules measured into the file (levelsinfile::Deferred): in the events' own
// rewrite of the file, else after the events' write (which checks that the file is as it read it), never in between;
// not after an interrupt. A set in use gets none: its sidecar is the target, and no whole-file rewrite happens under
// an open set (the rules measure what they need and store nothing).
SetResult preparedWithItsLevels(const StemSet& set, const std::optional<BeatGrid>& grid,
                                const prepareevents::Options& options, juce::AudioFormatManager& formats,
                                const prepareevents::Progress& progress, bool analysisRules, bool inUse)
{
    if (inUse)
        return prepareA3mkvSet(set, grid, options, formats, progress, analysisRules, inUse);
    levelsinfile::Deferred levels(set);
    auto measuring = options;
    measuring.storeA3mkvLevels = levels.writer();
    auto result = prepareA3mkvSet(set, grid, measuring, formats, progress, analysisRules, inUse, &levels);
    if (!levels.holdsLevels() || aborted(progress))
        return result;
    if (const auto why = levels.store(); why.isNotEmpty())
        result.line += "; levels not stored: " + why;
    return result;
}
} // namespace

SetResult prepareA3mkvFile(const juce::File& file, const prepareevents::Options& options,
                           juce::AudioFormatManager& formats, const prepareevents::Progress& progress, bool analysisRules,
                           bool inUse)
{
    const auto info = readA3mkvInfo(file);
    const auto set = a3mkvStemSet(file, info);
    if (!info.fiveTrack)
        return skippedSet(Outcome::damaged, set, "not a five-track .a3mkv, left alone");
    const AnalysisCache noCache{juce::File()};
    LibraryGrids grids;
    return preparedWithItsLevels(set, prepareevents::gridFor(set, noCache, grids), options, formats, progress,
                                 analysisRules, inUse);
}

SetResult prepareLibrarySet(const StemSet& set, const AnalysisCache& cache, LibraryGrids& grids,
                            const prepareevents::Options& options, juce::AudioFormatManager& formats,
                            const prepareevents::Progress& progress, bool analysisRules)
{
    const auto grid = prepareevents::gridFor(set, cache, grids);
    if (set.a3mkv)
        return preparedWithItsLevels(set, grid, options, formats, progress, analysisRules, false);
    if (set.numLoaded() > 0 && !stemevents::fileFor(set.firstFile()).exists())
        return skippedSet(Outcome::noEventsFile, set,
                          "loose stems without an events file beside them; none is made in the library");
    const auto result = prepareevents::prepareSet(set, grid, options, formats, progress);
    return {outcomeOf(result.verdict), result.message};
}
} // namespace eventsbatch

namespace
{
using eventsbatch::Group;
using eventsbatch::Outcome;

constexpr int exitOk = 0;
constexpr int exitFailure = 2;

class Tally
{
public:
    void count(Outcome outcome) { ++counts[outcome]; }

    bool anyFailed() const { return total(Group::failed) > 0; }

    // "done 2 (1 wrote, 1 unchanged), skipped 1 (1 kept), failed 0"
    juce::String summary() const
    {
        return group("done", Group::done) + ", " + group("skipped", Group::skipped) + ", " + group("failed", Group::failed);
    }

private:
    int total(Group g) const
    {
        int n = 0;
        for (const auto& [outcome, count] : counts)
            n += eventsbatch::groupOf(outcome) == g ? count : 0;
        return n;
    }

    juce::String group(const char* name, Group g) const
    {
        juce::StringArray reasons;
        for (const auto outcome : eventsbatch::allOutcomes)
            if (eventsbatch::groupOf(outcome) == g && counts.count(outcome) > 0)
                reasons.add(juce::String(counts.at(outcome)) + " " + eventsbatch::reasonOf(outcome));
        const auto head = juce::String(name) + " " + juce::String(total(g));
        return reasons.isEmpty() ? head : head + " (" + reasons.joinIntoString(", ") + ")";
    }

    std::map<Outcome, int> counts;
};

std::vector<StemSet> setsToVisit(const EventsOptions& options, juce::AudioFormatManager& formats)
{
    auto sets = StemSet::scanFolder(options.library, formats);
    if (options.only.isNotEmpty())
        sets.erase(std::remove_if(sets.begin(), sets.end(), [&](const StemSet& s) { return s.name != options.only; }),
                   sets.end());
    return sets;
}
} // namespace

int prepareLibraryEvents(const EventsOptions& options, const std::function<bool()>& cancelled, std::ostream& out,
                         std::ostream& err)
{
    if (!options.library.isDirectory())
    {
        err << "a3tunes events: not a folder: " << options.library.getFullPathName() << "\n";
        return exitFailure;
    }
    juce::AudioFormatManager formats;
    formats.registerBasicFormats();
    const auto sets = setsToVisit(options, formats);
    if (options.only.isNotEmpty() && sets.empty())
    {
        err << "a3tunes events: no set called " << options.only << "\n";
        return exitFailure;
    }

    const AnalysisCache cache(options.cache);
    LibraryGrids grids;
    prepareevents::Options prepare;
    prepare.rules = options.rules;
    prepare.replace = options.replace;
    prepare.dryRun = options.dryRun;
    prepareevents::Progress progress;
    progress.shouldAbort = cancelled;

    Tally tally;
    size_t visited = 0;
    for (const auto& set : sets)
    {
        ++visited;
        const auto result = cancelled() ? eventsbatch::abortedSet(set)
                                        : eventsbatch::prepareLibrarySet(set, cache, grids, prepare, formats, progress,
                                                                                       options.analysisRules);
        tally.count(result.outcome);
        out << result.line << "\n";
        out.flush();
        if (result.outcome == Outcome::interrupted)
            break;
    }

    out << tally.summary();
    if (const auto notVisited = sets.size() - visited; notVisited > 0)
        out << "; interrupted, " << notVisited << (notVisited == 1 ? " set" : " sets") << " not visited";
    out << "\n";
    return tally.anyFailed() ? exitFailure : exitOk;
}

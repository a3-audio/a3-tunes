// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "AnalyzeFinish.h"

#include "A3mkvInfo.h"
#include "A3mkvWaveform.h"
#include "AnalyzeCommand.h"
#include "AnalyzeCues.h"
#include "AnalyzeStore.h"
#include "EventsBatch.h"
#include "FoldSidecar.h"
#include "WaveformPeaks.h"

#include <a3t/Attachments.h>
#include <a3t/Json.h>
#include <a3t/Reader.h>
#include <a3t/Sidecar.h>

#include <memory>
#include <optional>
#include <ostream>
#include <streambuf>
#include <string>

namespace analyzefinish
{
std::pair<bool, juce::String> renewEvents(const juce::File& a3mkv, const std::function<bool()>& cancelled, bool inUse)
{
    // `--rules v5 --replace`, as Options.cpp reads them.
    prepareevents::Options options;
    options.rules = eventrules::RuleSet::v4;
    options.replace = true;
    prepareevents::Progress progress;
    progress.shouldAbort = cancelled;
    juce::AudioFormatManager formats;
    formats.registerBasicFormats();
    const auto result = eventsbatch::prepareA3mkvFile(a3mkv, options, formats, progress, true, inUse);
    return {eventsbatch::groupOf(result.outcome) == eventsbatch::Group::done, result.line};
}

namespace
{

juce::String namesOf(const std::vector<a3t::Cue>& cues)
{
    juce::StringArray names;
    for (const auto& cue : cues)
        names.add(cue.name);
    return names.joinIntoString(", ");
}

// Where the set's first sound starts: from its stored waveform (every track, the original and the stems), else from
// one computed from its audio as `a3tunes add-waveform` would store it.
std::optional<double> firstSoundOf(const juce::File& a3mkv, const a3t::TrackLayout& layout, const std::function<bool()>& cancelled)
{
    if (const auto stored = a3t::readWaveform(a3mkv))
        return analyzecues::firstSoundSeconds(*stored);
    const auto computed = computeA3mkvWaveform(a3mkv, layout, defaultColumnsPerSecond, cancelled);
    return computed.waveform ? analyzecues::firstSoundSeconds(*computed.waveform) : std::nullopt;
}

// `cues` in place of the file's own by the fold's route (fold::writeInto), as the file will hold them, its revision one up.
fold::Result cuesIntoFile(const SaveBase& base, const std::vector<a3t::Cue>& cues)
{
    return fold::writeInto(base, [&cues](a3t::A3tData& data, int revision) -> juce::String {
        data.cues = a3t::cuesFromVar(a3t::cuesToVar(cues));
        data.revision = revision + 1;
        if (const auto problem = a3t::checkValues(data); problem.isNotEmpty())
            return "because the cues break the format: " + problem;
        return {};
    });
}

// The suggested cues beside the cues the set plays now (its sidecar's, else its own): into the file when the rig keeps
// no sidecar beside it and the set is not in use, else into the rig's sidecar; in use without one, left for later (no
// sidecar is made in the library).
std::pair<int, juce::String> setCues(const juce::File& a3mkv, const std::function<bool()>& cancelled, bool inUse)
{
    // Taken before the file is read, so a write by another meanwhile refuses the write into it.
    const auto base = fold::baseOf(a3mkv);
    const auto own = a3t::openTrack(a3mkv);
    if (own.status != a3t::Status::ok)
        return {0, "hot cues: the file does not read"};
    const auto analysis = analyzestore::read(own.data);
    if (!analysis)
        return {0, "hot cues: no analysis stored"};

    const auto played = a3t::openTrackWithSidecar(a3mkv);
    const auto sidecarFile = played.appliedSidecar != juce::File() ? played.appliedSidecar : a3t::sidecarFileFor(a3mkv);
    const auto found = a3t::loadSidecar(sidecarFile);
    if (const auto why = eventsbatch::whySidecarIsLeftAlone(found, own.data); why.isNotEmpty())
        return {0, "hot cues: " + why + ", left alone (" + sidecarFile.getFileName() + ")"};
    const bool intoFile = found.status == a3t::Status::none && eventsbatch::writesIntoFile(base, inUse);
    if (found.status == a3t::Status::none && !intoFile)
        return {0, "hot cues: open on a deck, left for later"};

    const auto& grid = played.data.analysis.grid;
    if (!grid || grid->bpm <= 0)
        return {0, "hot cues: none, the set has no grid"};
    analyzecues::Context context;
    context.grid.bpm = grid->bpm;
    context.grid.firstBeat = grid->firstBeat;
    context.beatsPerBar = grid->beatsPerBar;
    context.lengthSeconds = readA3mkvInfo(a3mkv).lengthSeconds;
    context.firstSoundSeconds = firstSoundOf(a3mkv, own.layout, cancelled);
    const auto added = analyzecues::suggest(*analysis, played.data.cues, context);
    if (added.empty())
        return {0, "hot cues: none added, the pads or their places are taken"};

    a3t::A3tData cues;
    cues.cues = played.data.cues;
    cues.cues.insert(cues.cues.end(), added.begin(), added.end());
    a3t::canonicalOrder(cues);
    if (intoFile)
    {
        if (const auto written = cuesIntoFile(*base, cues.cues); written.kind != fold::Kind::written)
            return {0, "hot cues: " + written.text};
    }
    else
    {
        auto next = eventsbatch::sidecarToWrite(found, own.data);
        next.cues = cues.cues;
        if (!a3t::saveSidecar(sidecarFile, next))
            return {0, "hot cues: cannot write " + sidecarFile.getFileName()};
    }
    const auto count = (int)added.size();
    return {count, "hot cues: " + juce::String(count) + " set (" + namesOf(added) + ")"};
}
} // namespace

namespace
{
// Passes everything on to `to` and keeps the whole lines it saw.
class LineTee : public std::streambuf
{
public:
    explicit LineTee(std::ostream& target) : to(target) {}

    juce::StringArray lines;

protected:
    int overflow(int c) override
    {
        if (c == traits_type::eof())
            return traits_type::not_eof(c);
        to.put((char)c);
        if (c == '\n')
        {
            lines.add(juce::String::fromUTF8(pending.data(), (int)pending.size()).trim());
            pending.clear();
        }
        else
            pending.push_back((char)c);
        return c;
    }

    int sync() override
    {
        to.flush();
        return 0;
    }

private:
    std::ostream& to;
    std::string pending;
};

// The key step beside the server's job: the original is read now (nothing else writes the file yet), the detector
// works on that copy on its own thread, and the key is written once the analysis is stored.
analyzekey::Background startKey(const juce::File& file, const analyzekey::Place& place, const std::function<bool()>& cancelled)
{
    if (!place.active() || analyzekey::hasKey(file))
        return {};
    auto mono = std::make_shared<analyzekey::Mono>(analyzekey::readMono(file, cancelled));
    return analyzekey::Background(place, [mono] { return *mono; });
}

bool holdsAnalysis(const juce::File& a3mkv)
{
    const auto opened = a3t::openTrack(a3mkv);
    return opened.status == a3t::Status::ok && analyzestore::read(opened.data).has_value();
}

// Any 3D event the set plays: its sidecar's, else its own.
bool holdsEvents(const juce::File& a3mkv)
{
    return !a3t::openTrackWithSidecar(a3mkv).data.events.empty();
}


const juce::String commandPrefix = "a3tunes analyze: ";

// The first thing the command said was wrong: its error, else a file it failed or refused.
juce::String problemOf(const juce::StringArray& errLines, const juce::StringArray& outLines, bool& serverUnusable)
{
    for (const auto& line : errLines)
        if (line.isNotEmpty())
        {
            serverUnusable = true;
            return line.startsWith(commandPrefix) ? line.substring(commandPrefix.length()) : line;
        }
    for (const auto& line : outLines)
        if (line.startsWith("failed ") || line.startsWith("refused ") || line.startsWith("interrupted "))
            return plainFileLine(line);
    return "not analysed";
}
} // namespace

juce::String plainFileLine(const juce::String& line)
{
    const auto rest = line.fromFirstOccurrenceOf("  ", false, false);
    const auto path = rest.upToFirstOccurrenceOf("  (", false, false);
    const auto why = rest.fromFirstOccurrenceOf("  (", false, false).dropLastCharacters(1);
    return juce::File(path).getFileName() + (why.isNotEmpty() ? ": " + why : juce::String());
}

Analysed analyzeAndFinish(const juce::File& a3mkv, const Server& server, bool force,
                          const std::function<bool()>& cancelled,
                          const std::function<void(const juce::String& stage)>& onStage, std::ostream& out,
                          std::ostream& err)
{
    Analysed result;
    const bool inUse = server.inUse && server.inUse(a3mkv);
    const auto missing = missingOf(a3mkv);
    const auto analyseAgain = force || missing == Missing::finalAnalysis;
    const auto had = holdsAnalysis(a3mkv) && missing != Missing::finalAnalysis;
    auto keyJob = (had && !force) ? analyzekey::Background{} : startKey(a3mkv, server.key, cancelled);
    if (onStage)
        onStage("analyze");
    AnalyzeOptions options;
    options.target = a3mkv;
    options.force = analyseAgain;
    options.checkEvents = false; // this chain checks (skipped) or renews (analysed now) them itself
    options.endpoint = server.endpoint;
    LineTee outTee(out), errTee(err);
    std::ostream outLines(&outTee), errLines(&errTee);
    const auto exit = analyzeLibrary(options, server.environment, server.home, server.makeClient, cancelled, outLines,
                                     errLines);
    outLines.flush();
    errLines.flush();
    result.stopped = cancelled();
    if (exit == 0 && had && !force)
    {
        result.ok = result.skipped = true;
        if (!result.stopped)
        {
            result.events = checkEvents(a3mkv, cancelled, inUse);
            out << a3mkv.getFileName() << ": " << result.status() << "\n" << std::flush;
        }
        return result;
    }
    if (exit != 0 || result.stopped || !holdsAnalysis(a3mkv))
    {
        result.problem = result.stopped ? juce::String("interrupted")
                                        : problemOf(errTee.lines, outTee.lines, result.serverUnusable);
        return result;
    }
    if (onStage)
        onStage("finish");
    result.finished = finishSet(a3mkv, cancelled, inUse);
    out << "3D events: " << result.finished.eventsLine << "\n";
    if (result.finished.cuesLine.isNotEmpty())
        out << a3mkv.getFileName() << ": " << result.finished.cuesLine << "\n";
    out << std::flush;
    result.ok = true;
    if (keyJob.running())
    {
        result.keyed = keyJob.finish(a3mkv);
        if (const auto line = result.keyed.line(); line.isNotEmpty())
            out << a3mkv.getFileName() << ": " << line << "\n" << std::flush;
    }
    if (!server.enrich.enabled || cancelled())
        return result;
    if (onStage)
        onStage("enrich");
    result.enriched = enrichset::enrichSet(a3mkv, server.enrich, cancelled);
    if (const auto line = result.enriched.line(); line.isNotEmpty())
        out << a3mkv.getFileName() << ": " << line << "\n" << std::flush;
    return result;
}

EventsCheck checkEvents(const juce::File& a3mkv, const std::function<bool()>& cancelled, bool inUse)
{
    using State = EventsCheck::State;
    const auto played = a3t::openTrackWithSidecar(a3mkv);
    if (played.status != a3t::Status::ok)
        return {State::notMade, "the file does not read"};
    if (!played.data.events.empty())
        return {State::present, {}};
    if (played.layout.stemCount() != a3t::numStems)
        return {State::noStems, {}};
    const auto& grid = played.data.analysis.grid;
    if (!grid || grid->bpm <= 0)
        return {State::noGrid, {}};
    const auto [ran, line] = renewEvents(a3mkv, cancelled, inUse);
    if (!ran)
        return {State::notMade, line};
    return {holdsEvents(a3mkv) ? State::added : State::noneToMake, line};
}

juce::String EventsCheck::status(bool skipped) const
{
    if (state == State::added)
        return "events added";
    const juce::String prefix = skipped ? "skipped, " : "";
    switch (state)
    {
        case State::present: return prefix + "events present";
        case State::noStems: return prefix + "no stems, no 3D events";
        case State::noGrid: return prefix + "no grid, no 3D events";
        case State::noneToMake: return prefix + "no 3D events to make (" + line + ")";
        case State::notMade: return prefix + "events not made: " + line;
        case State::added: break;
    }
    return prefix + "events added";
}

juce::String Analysed::status() const
{
    if (!ok)
        return "not analysed: " + problem;
    if (skipped)
        return events ? events->status(true) : juce::String("skipped");
    return "analysed";
}

Missing missingOf(const juce::File& a3mkv)
{
    const auto own = a3t::openTrack(a3mkv);
    if (own.status != a3t::Status::ok || own.layout.stemCount() != a3t::numStems)
        return Missing::nothing;
    const auto analysis = analyzestore::read(own.data);
    if (!analysis)
        return Missing::nothing;
    if (!analysis->complete)
        return Missing::finalAnalysis;
    return holdsEvents(a3mkv) ? Missing::nothing : Missing::events;
}

Finished finishSet(const juce::File& a3mkv, const std::function<bool()>& cancelled, bool inUse)
{
    Finished finished;
    const auto [renewed, eventsLine] = renewEvents(a3mkv, cancelled, inUse);
    finished.eventsRenewed = renewed;
    finished.eventsLine = eventsLine;
    if (cancelled())
        return finished;
    const auto [count, cuesLine] = setCues(a3mkv, cancelled, inUse);
    finished.cuesSet = count;
    finished.cuesLine = cuesLine;
    return finished;
}
} // namespace analyzefinish

// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "AnalyzeFinish.h"

#include "A3mkvInfo.h"
#include "AnalyzeCues.h"
#include "AnalyzeStore.h"
#include "EventsBatch.h"

#include <a3t/Reader.h>
#include <a3t/Sidecar.h>

namespace analyzefinish
{
namespace
{
std::pair<bool, juce::String> renewEvents(const juce::File& a3mkv, const std::function<bool()>& cancelled)
{
    // `--rules v5 --replace`, as Options.cpp reads them.
    prepareevents::Options options;
    options.rules = eventrules::RuleSet::v4;
    options.replace = true;
    prepareevents::Progress progress;
    progress.shouldAbort = cancelled;
    juce::AudioFormatManager formats;
    formats.registerBasicFormats();
    const auto result = eventsbatch::prepareA3mkvFile(a3mkv, options, formats, progress, true);
    return {eventsbatch::groupOf(result.outcome) == eventsbatch::Group::done, result.line};
}

juce::String namesOf(const std::vector<a3t::Cue>& cues)
{
    juce::StringArray names;
    for (const auto& cue : cues)
        names.add(cue.name);
    return names.joinIntoString(", ");
}

// The suggested cues into the sidecar, beside the cues the set plays now (its sidecar's, else its own).
std::pair<int, juce::String> setCues(const juce::File& a3mkv)
{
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

    const auto& grid = played.data.analysis.grid;
    if (!grid || grid->bpm <= 0)
        return {0, "hot cues: none, the set has no grid"};
    analyzecues::Context context;
    context.grid.bpm = grid->bpm;
    context.grid.firstBeat = grid->firstBeat;
    context.beatsPerBar = grid->beatsPerBar;
    context.lengthSeconds = readA3mkvInfo(a3mkv).lengthSeconds;
    const auto added = analyzecues::suggest(*analysis, played.data.cues, context);
    if (added.empty())
        return {0, "hot cues: none added, the pads or their places are taken"};

    a3t::A3tData cues;
    cues.cues = played.data.cues;
    cues.cues.insert(cues.cues.end(), added.begin(), added.end());
    a3t::canonicalOrder(cues);
    auto next = eventsbatch::sidecarToWrite(found, own.data);
    next.cues = cues.cues;
    if (!a3t::saveSidecar(sidecarFile, next))
        return {0, "hot cues: cannot write " + sidecarFile.getFileName()};
    const auto count = (int)added.size();
    return {count, "hot cues: " + juce::String(count) + " set (" + namesOf(added) + ")"};
}
} // namespace

Finished finishSet(const juce::File& a3mkv, const std::function<bool()>& cancelled)
{
    Finished finished;
    const auto [renewed, eventsLine] = renewEvents(a3mkv, cancelled);
    finished.eventsRenewed = renewed;
    finished.eventsLine = eventsLine;
    if (cancelled())
        return finished;
    const auto [count, cuesLine] = setCues(a3mkv);
    finished.cuesSet = count;
    finished.cuesLine = cuesLine;
    return finished;
}
} // namespace analyzefinish

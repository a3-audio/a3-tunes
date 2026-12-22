// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "OneUpload.h"

#include "A3mkvWaveform.h"
#include "Analysis.h"
#include "AnalyzeCues.h"
#include "AnalyzeFinish.h"
#include "AnalyzeOnGrid.h"
#include "AnalyzeStore.h"
#include "CachedGrid.h"
#include "FileLock.h"
#include "InputAudio.h"
#include "WaveformPeaks.h"

#include <a3t/Cache.h>
#include <a3t/Reader.h>

namespace oneupload
{
namespace
{
constexpr int beatsPerBar = 4;

// A new object with the same members and `name` set: the data's extra may be shared with whoever read it.
juce::var withMember(const juce::var& extra, const char* name, const juce::var& value)
{
    auto* made = new juce::DynamicObject();
    if (const auto* old = extra.getDynamicObject())
        for (const auto& property : old->getProperties())
            made->setProperty(property.name, property.value);
    made->setProperty(name, value);
    return juce::var(made);
}

a3t::Grid gridOf(const BeatGrid& found)
{
    a3t::Grid grid;
    grid.bpm = found.bpm;
    grid.firstBeat = found.firstBeat;
    grid.beatsPerBar = beatsPerBar;
    grid.gridVersion = CachedGrid::currentVersion;
    // The format names no "beat-this" method (gridMethods: btrack, manual, unknown).
    grid.method = juce::String("unknown");
    return grid;
}

a3t::StemSource stemSourceOf(const StemSourceInfo& info)
{
    a3t::StemSource source;
    source.method = info.method;
    source.modelSet = info.modelSet;
    if (info.separatorVersion.isNotEmpty())
        source.separatorVersion = info.separatorVersion;
    source.createdAt = info.createdAt;
    return source;
}

std::optional<BeatGrid> gridOfFile(const a3t::A3tData& data)
{
    if (!data.analysis.grid || data.analysis.grid->bpm <= 0)
        return std::nullopt;
    BeatGrid grid;
    grid.bpm = data.analysis.grid->bpm;
    grid.firstBeat = data.analysis.grid->firstBeat;
    return grid;
}

// The five-track waveform and the final analysis, written as one locked step after the stems are in.
juce::String storeWaveformAndAnalysis(const juce::File& a3mkv, const analyze::Result& analysis,
                                      const std::function<bool()>& cancelled)
{
    // The lock addStems takes, in the cache (a3t::lockPathFor); without it nothing is written, as there.
    FileLock lock(a3t::lockPathFor(a3mkv));
    if (lock.acquire() != FileLock::Result::acquired)
        return "waveform and final analysis not stored: no write lock outside the library (the cache folder "
               + a3t::cacheDir().getFullPathName() + " cannot be used)";
    const auto opened = a3t::openTrack(a3mkv);
    if (opened.status != a3t::Status::ok)
        return "the file does not read after the stems went in: " + opened.error;
    juce::StringArray problems;
    const auto computed = computeA3mkvWaveform(a3mkv, opened.layout, defaultColumnsPerSecond, cancelled);
    if (computed.waveform)
    {
        a3t::AnalysisAttachments attachments;
        attachments.waveform = computed.waveform;
        if (const auto added = a3t::addAttachments(a3mkv, attachments); !added.ok)
            problems.add("waveform not stored: " + added.error);
    }
    else
        problems.add("waveform not computed: " + computed.problem);
    if (const auto problem = analyzestore::store(a3mkv, analysis); problem.isNotEmpty())
        problems.add("final analysis not stored: " + problem);
    return problems.joinIntoString("; ");
}
} // namespace

StemAdder realStemAdder()
{
    return [](const juce::File& a3mkv, const a3t::AddStemsRequest& request) { return a3t::addStems(a3mkv, request); };
}

void putGrid(a3t::A3tData& data, const analyze::Result& grid, const a3t::Waveform& originalWaveform,
             double lengthSeconds)
{
    data.analysis.extra = withMember(data.analysis.extra, analyzestore::key, analyze::toVar(grid));
    const auto found = analyze::setGridFrom(grid);
    if (!found)
        return;
    data.analysis.grid = gridOf(*found);
    data.analysis.bpm = found->bpm;

    analyzecues::Context context;
    context.grid = *found;
    context.beatsPerBar = beatsPerBar;
    context.lengthSeconds = lengthSeconds;
    context.firstSoundSeconds = analyzecues::firstSoundSeconds(originalWaveform);
    const auto added = analyzecues::suggest(grid, data.cues, context);
    data.cues.insert(data.cues.end(), added.begin(), added.end());
    a3t::canonicalOrder(data);
}

juce::String writeOriginalOnlySet(const juce::File& original, const juce::File& output, a3t::A3tData data,
                                  const analyze::Result& grid)
{
    juce::String problem;
    const auto reader = openInputAudio(original, problem);
    if (reader == nullptr)
        return problem;
    const auto seconds = (double) reader->lengthInSamples / reader->sampleRate;
    auto waveform = computeOriginalWaveform(original, defaultColumnsPerSecond, problem);
    if (!waveform)
        return problem;
    putGrid(data, grid, *waveform, seconds);

    a3t::WriteRequest request;
    request.original = original;
    request.convert = a3t::ConvertTarget::flac44k24();
    request.output = output;
    request.attachments.waveform = std::move(*waveform);
    request.data = std::move(data);
    const auto written = a3t::writeTrack(request);
    return written.ok ? juce::String() : "writing " + output.getFullPathName() + " failed: " + written.error;
}

bool holdsOriginalOnly(const juce::File& a3mkv)
{
    const auto opened = a3t::openTrack(a3mkv);
    return opened.status == a3t::Status::ok && opened.layout.audioTracks == 1;
}

StageTwo addStemsAndFinish(const juce::File& a3mkv, const StemsToAdd& add, const StemAdder& adder,
                           const std::function<bool()>& cancelled,
                           const std::function<void(const juce::String& stage)>& onStage)
{
    StageTwo result;
    if (onStage)
        onStage("stems");
    const auto opened = a3t::openTrack(a3mkv);
    if (opened.status != a3t::Status::ok)
    {
        result.problem = "the set does not read: " + opened.error;
        return result;
    }

    a3t::AddStemsRequest request;
    request.stems = add.stems;
    request.labels = add.labels;
    request.stemSource = stemSourceOf(add.source);
    juce::StringArray problems;
    // On the grid the set has now: the DJ may have corrected it while the stems were separated.
    if (const auto grid = gridOfFile(opened.data))
    {
        juce::String problem;
        if (auto sections = runSectionAnalysis(add.stems, add.labels, *grid, problem, cancelled))
            request.attachments.sections = std::move(*sections);
        else
            problems.add("sections not analysed: " + problem);
    }
    if (cancelled && cancelled())
    {
        result.problem = "interrupted";
        return result;
    }
    const auto added = (adder ? adder : realStemAdder())(a3mkv, request);
    if (!added.ok)
    {
        result.problem = added.error;
        return result;
    }
    result.stemsAdded = true;

    if (const auto problem = storeWaveformAndAnalysis(a3mkv, add.analysis, cancelled); problem.isNotEmpty())
        problems.add(problem);
    if (cancelled && cancelled())
        problems.add("interrupted before the 3D events");
    else
    {
        if (onStage)
            onStage("events");
        const auto [ran, line] = analyzefinish::renewEvents(a3mkv, cancelled ? cancelled : [] { return false; });
        result.eventsLine = line;
        if (!ran)
            problems.add("3D events: " + line);
    }
    result.problem = problems.joinIntoString("; ");
    result.finished = problems.isEmpty();
    return result;
}
} // namespace oneupload

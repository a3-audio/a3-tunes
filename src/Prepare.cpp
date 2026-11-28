// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "Prepare.h"

#include "Analysis.h"
#include "CachedGrid.h"
#include "PreparedEvents.h"
#include "Separator.h"
#include "TokenCommand.h"
#include "WaveformPeaks.h"
#include "a3t/Writer.h"

namespace
{
constexpr int exitOk = 0;
constexpr int exitFailure = 2;

struct Tools
{
    juce::File separator, events, ffmpeg;
};

// Removes the work dir on every path, and --out too when prepare made it and left it empty.
class WorkDirGuard
{
public:
    WorkDirGuard(const juce::File& outDir, bool outDirIsOurs)
        : out(outDir), ownsOut(outDirIsOurs), dir(outDir.getNonexistentChildFile(".a3tunes-work", ""))
    {
    }
    ~WorkDirGuard()
    {
        dir.deleteRecursively();
        if (ownsOut && out.getNumberOfChildFiles(juce::File::findFilesAndDirectories) == 0)
            out.deleteFile();
    }
    WorkDirGuard(const WorkDirGuard&) = delete;
    WorkDirGuard& operator=(const WorkDirGuard&) = delete;

    const juce::File& path() const { return dir; }

private:
    juce::File out;
    bool ownsOut;
    juce::File dir;
};

std::optional<juce::File> findSeparator(const PrepareOptions& options, const PrepareEnvironment& environment)
{
    auto inVenv = separatorExecutable(defaultSeparatorVenv(environment.home));
    if (inVenv.existsAsFile())
        return inVenv;
    return findTool("stemseparator", options.toolsDir);
}

// Every tool the run needs, found before the paid separation starts.
std::optional<Tools> findTools(const PrepareOptions& options, const PrepareEnvironment& environment,
                               juce::String& problem)
{
    auto separator = findSeparator(options, environment);
    if (!separator)
    {
        problem = "stemseparator not found: run a3tunes setup first";
        return std::nullopt;
    }
    auto events = findTool("stemdeck-prepare-events", options.toolsDir);
    if (!events)
    {
        problem = "stemdeck-prepare-events (StemDeck's event rules) not found: point at the folder that holds it "
                  "with --tools-dir";
        return std::nullopt;
    }
    auto ffmpeg = findTool("ffmpeg", options.toolsDir);
    if (!ffmpeg)
    {
        problem = "ffmpeg (needed by the event rules) not found on PATH or in --tools-dir";
        return std::nullopt;
    }
    return Tools{*separator, *events, *ffmpeg};
}

// "1 - low.flac" gives "low".
std::array<juce::String, 4> labelsOf(const std::array<juce::File, 4>& stems)
{
    std::array<juce::String, 4> labels;
    for (size_t s = 0; s < stems.size(); ++s)
        labels[s] = stems[s].getFileNameWithoutExtension().fromFirstOccurrenceOf(" - ", false, false);
    return labels;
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

a3t::Grid gridOf(const BeatGrid& found)
{
    a3t::Grid grid;
    grid.bpm = found.bpm;
    grid.firstBeat = found.firstBeat;
    grid.beatsPerBar = 4;
    grid.gridVersion = CachedGrid::currentVersion;
    // a3-analysis finds the grid with its own tempo and downbeat search, not BTrack.
    grid.method = juce::String("unknown");
    return grid;
}

struct Stages
{
    SeparationResult separation;
    std::array<juce::String, 4> labels;
    AnalysisResult analysis;
    a3t::Waveform waveform;
    std::vector<a3t::Event> events;
};

a3t::WriteRequest writeRequestOf(const PrepareOptions& options, const juce::File& output, const Stages& stages)
{
    a3t::WriteRequest request;
    request.original = options.input;
    request.stems.assign(stages.separation.stems.begin(), stages.separation.stems.end());
    request.convert = a3t::ConvertTarget::flac44k24();
    request.output = output;
    request.attachments.waveform = stages.waveform;
    request.attachments.sections = stages.analysis.sections;

    auto& data = request.data;
    data.track.title = options.input.getFileNameWithoutExtension();
    for (size_t s = 0; s < stages.labels.size(); ++s)
        data.stems[s].label = stages.labels[s];
    data.analysis.bpm = stages.analysis.grid.bpm;
    data.analysis.grid = gridOf(stages.analysis.grid);
    data.stemSource = stemSourceOf(stages.separation.source);
    data.events = stages.events;
    return request;
}

class Run
{
public:
    Run(const PrepareOptions& o, const PrepareEnvironment& e, ToolRunner& r, std::ostream& progress, std::ostream& errors)
        : options(o), environment(e), runner(r), out(progress), err(errors)
    {
    }

    int operator()()
    {
        const auto output = options.out.getChildFile(options.input.getFileNameWithoutExtension() + ".a3mkv");
        if (output.exists() && !options.force)
            return fail(output.getFullPathName() + " exists; use --force to replace it");

        juce::String problem;
        const auto cost = estimateCost(options.input, options.models, problem);
        if (!cost)
            return fail(problem);
        out << describeCost(*cost) << "\n";
        if (cost->audioSeconds > longestTrackSeconds)
            return fail("the track is " + juce::String(cost->audioSeconds / 60.0, 1)
                        + " min long; the separator takes 20 min at most");
        if (options.dryRun)
            return exitOk;

        const auto tools = findTools(options, environment, problem);
        if (!tools)
            return fail(problem);
        const auto token = readToken(environment.variables, environment.home, problem);
        if (!token)
            return fail(problem);
        tokenValues = environmentFor(*token);

        const auto outWasThere = options.out.isDirectory();
        if (!options.out.createDirectory())
            return fail("cannot create " + options.out.getFullPathName());
        WorkDirGuard work(options.out, !outWasThere);
        if (!work.path().createDirectory())
            return fail("cannot create " + work.path().getFullPathName());

        return runStages(*tools, *token, work.path(), output);
    }

private:
    int runStages(const Tools& tools, const ModalToken& token, const juce::File& work, const juce::File& output)
    {
        Stages stages;
        out << "separating the stems on Modal (set " << options.models << ")\n" << std::flush;
        SeparationJob job;
        job.input = options.input;
        job.workDir = work.getChildFile("stems");
        job.models = options.models;
        job.separator = tools.separator;
        stages.separation = separate(job, token, runner);
        if (!stages.separation.ok)
            return fail(stages.separation.error);
        stages.labels = labelsOf(stages.separation.stems);

        out << "analysing tempo and sections\n" << std::flush;
        stages.analysis = runAnalysis(stages.separation.stems, stages.labels);
        if (!stages.analysis.ok)
            return fail(stages.analysis.error);
        out << "grid: " << juce::String(stages.analysis.grid.bpm, 2) << " BPM\n";

        juce::String problem;
        const auto& stems = stages.separation.stems;
        auto waveform = computeWaveform({options.input, stems[0], stems[1], stems[2], stems[3]},
                                        defaultColumnsPerSecond, problem);
        if (!waveform)
            return fail(problem);
        stages.waveform = std::move(*waveform);

        out << "preparing events\n" << std::flush;
        auto events = prepareEvents({stems, stages.labels, stages.analysis.grid, work, tools.events, tools.ffmpeg}, runner);
        if (!events.ok)
            return fail(events.error);
        stages.events = std::move(events.events);

        out << "writing " << output.getFullPathName() << "\n" << std::flush;
        const auto written = a3t::writeTrack(writeRequestOf(options, output, stages));
        if (!written.ok)
            return fail("writing " + output.getFullPathName() + " failed: " + written.error);
        out << "wrote " << output.getFullPathName() << " (4 stems, " << stages.events.size() << " events)\n";
        return exitOk;
    }

    int fail(const juce::String& message)
    {
        err << "a3tunes prepare: " << redactValues(message, tokenValues) << "\n";
        return exitFailure;
    }

    const PrepareOptions& options;
    const PrepareEnvironment& environment;
    ToolRunner& runner;
    std::ostream& out;
    std::ostream& err;
    juce::StringPairArray tokenValues;
};
} // namespace

PrepareEnvironment processPrepareEnvironment()
{
    return {processEnvironment(), juce::File::getSpecialLocation(juce::File::userHomeDirectory)};
}

int prepare(const PrepareOptions& options, const PrepareEnvironment& environment, ToolRunner& runner,
            std::ostream& out, std::ostream& err)
{
    return Run(options, environment, runner, out, err)();
}

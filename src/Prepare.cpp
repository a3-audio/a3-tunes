// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "Prepare.h"

#include "Analysis.h"
#include "CachedGrid.h"
#include "PreparedEvents.h"
#include "Separator.h"
#include "TokenCommand.h"
#include "InputAudio.h"
#include "WaveformPeaks.h"
#include "a3t/Writer.h"

#include <cstdlib>
#include <sys/stat.h>
#include <unistd.h>

namespace
{
constexpr int exitOk = 0;
constexpr int exitFailure = 2;

struct Tools
{
    juce::File separator, events, ffmpeg;
    juce::String separatorVersion; // setup's record, for the venv separator only
};

// Removes the work dir on every path. It lives outside --out: a library scan of --out (StemDeck,
// a3-analysis, the event rules) would otherwise see the stems in it as a set.
class WorkDirGuard
{
public:
    explicit WorkDirGuard(const juce::File& madeDir) : dir(madeDir) {}
    ~WorkDirGuard() { dir.deleteRecursively(); }
    WorkDirGuard(const WorkDirGuard&) = delete;
    WorkDirGuard& operator=(const WorkDirGuard&) = delete;

    const juce::File& path() const { return dir; }

private:
    juce::File dir;
};

// The separator returns 44.1 kHz stems whose length it rounds itself after resampling; the writer
// needs them exactly as long as the original, so only 44.1 kHz input is taken. Its own mono or
// stereo is kept on track 0.
juce::String checkInputShape(const juce::File& input)
{
    juce::String problem;
    auto reader = openInputAudio(input, problem);
    if (reader == nullptr)
        return problem;
    if (reader->sampleRate != 44100.0)
        return input.getFullPathName() + ": " + juce::String(juce::roundToInt(reader->sampleRate))
             + " Hz: convert to 44.1 kHz first";
    if (reader->numChannels > 2)
        return input.getFullPathName() + ": " + juce::String((int)reader->numChannels)
             + " channels: give mono or stereo";
    return {};
}

// --out must be creatable and writable, known before anything is paid for: it is made only at
// the very end. Either it is a directory, or its nearest existing parent is one we may write.
juce::String checkOutDir(const juce::File& out)
{
    if (out.exists() && !out.isDirectory())
        return out.getFullPathName() + " is not a directory";
    auto existing = out;
    while (!existing.exists() && existing.getParentDirectory() != existing)
        existing = existing.getParentDirectory();
    if (!existing.isDirectory())
        return existing.getFullPathName() + " is not a directory, so " + out.getFullPathName() + " cannot be made";
    if (::access(existing.getFullPathName().toRawUTF8(), W_OK | X_OK) != 0)
        return existing.getFullPathName() + " is not writable, so " + out.getFullPathName() + " cannot be written";
    return {};
}

juce::String notFound(const juce::String& tool, const juce::String& hint)
{
    return tool + " not found in --tools-dir, on PATH or in /usr/lib/stemdeck: " + hint;
}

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
        problem = notFound("stemseparator", "install it with a3tunes setup, or point at it with --tools-dir");
        return std::nullopt;
    }
    auto events = findTool("stemdeck-prepare-events", options.toolsDir);
    if (!events)
    {
        problem = notFound("stemdeck-prepare-events", "point --tools-dir at StemDeck's tools folder");
        return std::nullopt;
    }
    auto ffmpeg = findTool("ffmpeg", options.toolsDir);
    if (!ffmpeg)
    {
        problem = notFound("ffmpeg", "the event rules decode with it; install it or point --tools-dir at it");
        return std::nullopt;
    }
    const auto venv = defaultSeparatorVenv(environment.home);
    const auto version = *separator == separatorExecutable(venv) ? readSeparatorVersion(venv) : juce::String();
    return Tools{*separator, *events, *ffmpeg, version};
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

juce::File keptRoot(const juce::File& home)
{
    return home.getChildFile(".local/share/a3-tunes/kept");
}

// <kept root>/<local time>-<title>-XXXXXX, made by mkdtemp: unique and owner-only, as the root.
std::optional<juce::File> makeKeptDir(const juce::File& home, const juce::String& title)
{
    const auto root = keptRoot(home);
    if (!root.createDirectory() || ::chmod(root.getFullPathName().toRawUTF8(), 0700) != 0)
        return std::nullopt;
    const auto stamp = juce::Time::getCurrentTime().formatted("%Y%m%d-%H%M%S");
    auto pattern = root.getChildFile(stamp + "-" + title + "-XXXXXX").getFullPathName().toStdString();
    if (::mkdtemp(pattern.data()) == nullptr)
        return std::nullopt;
    return juce::File(juce::String(pattern));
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
        const auto output = outputFile();
        if (output.exists() && !options.force && !options.dryRun)
            return fail(existsMessage(output));

        if (auto problem = checkOutDir(options.out); problem.isNotEmpty())
            return fail(problem);
        if (auto problem = checkInputShape(options.input); problem.isNotEmpty())
            return fail(problem);
        juce::String problem;
        const auto cost = estimateCost(options.input, options.models, problem);
        if (!cost)
            return fail(problem);
        out << describeCost(*cost) << "\n";
        if (cost->audioSeconds > longestTrackSeconds)
            return fail("the track is " + juce::String(cost->audioSeconds / 60.0, 1)
                        + " min long; the separator takes 20 min at most");
        if (options.dryRun)
        {
            if (output.exists() && !options.force)
                err << "a3tunes prepare: warning: " << existsMessage(output) << "\n";
            return exitOk;
        }

        const auto tools = findTools(options, environment, problem);
        if (!tools)
            return fail(problem);
        const auto token = readToken(environment.variables, environment.home, problem);
        if (!token)
            return fail(problem);
        tokenValues = environmentFor(*token);

        const auto workDir = makeWorkDir(environment.tempRoot);
        if (!workDir)
            return fail("cannot create a work dir in " + environment.tempRoot.getFullPathName());
        WorkDirGuard work(*workDir);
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
        stages.separation.source.separatorVersion = tools.separatorVersion;
        stages.labels = labelsOf(stages.separation.stems);

        // From here on the stems are paid for: a failure keeps them instead of throwing them away.
        const auto result = afterSeparation(tools, work, output, stages);
        if (result != exitOk)
            keepStems(stages);
        return result;
    }

    int afterSeparation(const Tools& tools, const juce::File& work, const juce::File& output, Stages& stages)
    {
        stage = "analysis";
        out << "analysing tempo and sections\n" << std::flush;
        stages.analysis = runAnalysis(stages.separation.stems, stages.labels, [] { return interruptRequested(); });
        if (!stages.analysis.ok)
            return fail(stages.analysis.error);
        out << "grid: " << juce::String(stages.analysis.grid.bpm, 2) << " BPM\n";

        stage = "waveform";
        juce::String problem;
        const auto& stems = stages.separation.stems;
        auto waveform = computeWaveform({options.input, stems[0], stems[1], stems[2], stems[3]},
                                        defaultColumnsPerSecond, problem);
        if (!waveform)
            return fail(problem);
        stages.waveform = std::move(*waveform);

        stage = "events";
        out << "preparing events\n" << std::flush;
        auto events = prepareEvents({stems, stages.labels, stages.analysis.grid, work, tools.events, tools.ffmpeg}, runner);
        if (!events.ok)
            return fail(events.error);
        stages.events = std::move(events.events);

        stage = "write";
        return write(output, stages);
    }

    // --out is made only now, so a run that fails earlier leaves no folder behind.
    int write(const juce::File& output, const Stages& stages)
    {
        if (interruptRequested())
            return fail("interrupted");
        // Checked again: the run takes minutes, and someone may have written the file meanwhile.
        if (output.exists() && !options.force)
            return fail(existsMessage(output));
        const auto outWasThere = options.out.isDirectory();
        if (!options.out.createDirectory())
            return fail("cannot create " + options.out.getFullPathName());

        out << "writing " << output.getFullPathName() << "\n" << std::flush;
        const auto written = a3t::writeTrack(writeRequestOf(options, output, stages));
        if (!written.ok)
        {
            if (!outWasThere && options.out.getNumberOfChildFiles(juce::File::findFilesAndDirectories) == 0)
                options.out.deleteFile();
            return fail("writing " + output.getFullPathName() + " failed: " + written.error);
        }
        out << "wrote " << output.getFullPathName() << " (4 stems, " << stages.events.size() << " events)\n";
        return exitOk;
    }

    // After an interrupt the stage's own error (a killed tool, an aborted analysis) is a symptom.
    int fail(const juce::String& message)
    {
        lastError = redactValues(interruptRequested() ? juce::String("interrupted") : message, tokenValues);
        err << "a3tunes prepare: " << lastError << "\n";
        return exitFailure;
    }

    // Moves the separated stems into a kept folder of their own, named so StemDeck groups them as
    // one set, with a note on what failed. Kept folders are never removed by a3tunes.
    void keepStems(const Stages& stages)
    {
        const auto title = juce::File::createLegalFileName(options.input.getFileNameWithoutExtension());
        const auto folder = makeKeptDir(environment.home, title);
        if (!folder)
        {
            err << "a3tunes prepare: cannot create a folder in " << keptRoot(environment.home).getFullPathName()
                << " to keep the separated stems; they are lost\n";
            return;
        }
        const auto& stems = stages.separation.stems;
        for (size_t s = 0; s < stems.size(); ++s)
        {
            auto target = folder->getChildFile(title + " - " + juce::String((int)s + 1) + " - " + stages.labels[s] + ".flac");
            if (!stems[s].moveFileTo(target))
                err << "a3tunes prepare: could not keep stem " << (int)s + 1 << " (" << stems[s].getFullPathName() << ")\n";
        }
        writeKeptNote(*folder, stages);
        err << "a3tunes prepare: the separated stems (already paid for) are kept in " << folder->getFullPathName() << "\n"
            << "  next step: fix the cause above and run a3tunes prepare again (it separates again, billed again),\n"
            << "  or copy that folder into StemDeck's library, where the four stems play as one set.\n"
            << "  a3tunes never deletes kept folders; remove it by hand when it is no longer needed.\n";
    }

    void writeKeptNote(const juce::File& folder, const Stages& stages) const
    {
        const auto& source = stages.separation.source;
        juce::String note;
        note << "Stems kept by a3tunes prepare after a failure; nothing deletes this folder.\n"
             << "input: " << options.input.getFullPathName() << "\n"
             << "model set: " << source.modelSet << "\n"
             << "separator version: " << (source.separatorVersion.isNotEmpty() ? source.separatorVersion : "unknown") << "\n"
             << "separated at: " << source.createdAt << "\n"
             << "failed at stage: " << stage << "\n"
             << "error: " << lastError << "\n";
        folder.getChildFile("kept.txt").replaceWithText(note, false, false, "\n");
    }

    juce::File outputFile() const
    {
        return options.out.getChildFile(options.input.getFileNameWithoutExtension() + ".a3mkv");
    }

    static juce::String existsMessage(const juce::File& output)
    {
        return output.getFullPathName() + " exists; use --force to replace it";
    }

    const PrepareOptions& options;
    const PrepareEnvironment& environment;
    ToolRunner& runner;
    std::ostream& out;
    std::ostream& err;
    juce::StringPairArray tokenValues;
    juce::String stage;     // the stage running after the separation, for the kept note
    juce::String lastError; // what fail() said last
};
} // namespace

PrepareEnvironment processPrepareEnvironment()
{
    return {processEnvironment(), juce::File::getSpecialLocation(juce::File::userHomeDirectory),
            juce::File::getSpecialLocation(juce::File::tempDirectory)};
}

int prepare(const PrepareOptions& options, const PrepareEnvironment& environment, ToolRunner& runner,
            std::ostream& out, std::ostream& err)
{
    return Run(options, environment, runner, out, err)();
}

std::optional<juce::File> makeWorkDir(const juce::File& tempRoot)
{
    auto pattern = tempRoot.getChildFile("a3tunes-XXXXXX").getFullPathName().toStdString();
    if (::mkdtemp(pattern.data()) == nullptr)
        return std::nullopt;
    return juce::File(juce::String(pattern));
}

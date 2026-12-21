// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "Prepare.h"

#include "Analysis.h"
#include "AnalyzeFinish.h"
#include "CachedGrid.h"
#include "SeparationCost.h"
#include "SeparationToken.h"
#include "Separator.h"
#include "TokenCommand.h"
#include "InputAudio.h"
#include "InputTags.h"
#include "OneUpload.h"
#include "WaveformPeaks.h"
#include "a3t/Writer.h"

#include <cerrno>
#include <cstdlib>
#include <exception>
#include <fcntl.h>
#include <functional>
#include <sys/stat.h>
#include <unistd.h>

namespace
{
constexpr int exitOk = 0;
constexpr int exitFailure = 2;

struct Tools
{
    juce::File separator;
    juce::String separatorVersion; // setup's record, for the venv separator only
};

// Removes the work dir on every path. It lives outside --out: a library scan of --out (StemDeck,
// a3-analysis, the event rules) would otherwise see the stems in it as a set.
class WorkDirGuard
{
public:
    explicit WorkDirGuard(const juce::File& madeDir) : dir(madeDir) {}
    ~WorkDirGuard()
    {
        if (!released)
            dir.deleteRecursively();
    }
    // Paid stems may be in here: leave it until they are safely kept elsewhere.
    void release() { released = true; }
    void rearm() { released = false; }
    WorkDirGuard(const WorkDirGuard&) = delete;
    WorkDirGuard& operator=(const WorkDirGuard&) = delete;

    const juce::File& path() const { return dir; }

private:
    juce::File dir;
    bool released = false;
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
    return tool + " not found in --tools-dir, on PATH, in /usr/lib/a3tunes or in /usr/lib/stemdeck: " + hint;
}

// Only an absolute HOME counts; without one there is no venv to look in and the kept stems go to the temp dir.
bool usableHome(const juce::File& home)
{
    return home.getFullPathName().startsWithChar('/');
}

std::optional<juce::File> findSeparator(const PrepareOptions& options, const PrepareEnvironment& environment)
{
    if (!usableHome(environment.home))
        return findTool("stemseparator", options.toolsDir);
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
    const auto venv = usableHome(environment.home) ? defaultSeparatorVenv(environment.home) : juce::File();
    const auto version = usableHome(environment.home) && *separator == separatorExecutable(venv)
                             ? readSeparatorVersion(venv)
                             : juce::String();
    return Tools{*separator, version};
}

// "1 - low.flac" gives "low".
std::array<juce::String, 4> labelsOf(const std::array<juce::File, 4>& stems)
{
    std::array<juce::String, 4> labels;
    for (size_t s = 0; s < stems.size(); ++s)
        labels[s] = stems[s].getFileNameWithoutExtension().fromFirstOccurrenceOf(" - ", false, false);
    return labels;
}

// What a refused or failed server request says, with the contract's code when the text lacks it.
juce::String serverMessage(const ServiceError& error)
{
    if (error.code.isEmpty() || error.message.contains(error.code))
        return error.message;
    return error.message + " (" + error.code + ")";
}

juce::String modelSetMissing(const ServiceInfo& info, const juce::String& wanted)
{
    juce::StringArray offered;
    for (const auto& set : info.modelSets)
        offered.add(set.name);
    return "the separation server has no model set " + wanted + "; it offers " + offered.joinIntoString(", ");
}

// The cost line before the upload: GPU time from the server's hint, no price until Settings sets
// one (13.6h). Shown, never blocking.
juce::String serviceCostLine(double audioSeconds, const ModelSetInfo& set, const ServiceInfo& info)
{
    if (const auto cost = estimateServiceCost(audioSeconds, set, info.costHint, CostModel{}))
        return describeCost(*cost);
    return juce::String(audioSeconds / 60.0, 1) + " min of audio, set " + set.name
         + ", no cost estimate (the server names no checkpoint runs for it)";
}

juce::String tooLongMessage(double audioSeconds)
{
    return "the track is " + juce::String(audioSeconds / 60.0, 1) + " min long; the separator takes 20 min at most";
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
};

// The track's fields from the input's name and tags; what every set prepare writes starts from.
a3t::A3tData trackDataOf(const juce::File& input, std::ostream& err)
{
    a3t::A3tData data;
    data.track.title = input.getFileNameWithoutExtension();
    const auto tags = readInputTags(input);
    applyInputTags(tags, data.track);
    auto kept = sourceTagsOf(tags);
    data.track.tags = std::move(kept.tags);
    if (kept.skipped > 0)
        err << kept.skipped << " tags skipped\n";
    return data;
}

a3t::WriteRequest writeRequestOf(const PrepareOptions& options, const juce::File& output, const Stages& stages,
                                 std::ostream& err)
{
    a3t::WriteRequest request;
    request.original = options.input;
    request.stems.assign(stages.separation.stems.begin(), stages.separation.stems.end());
    request.convert = a3t::ConvertTarget::flac44k24();
    request.output = output;
    request.attachments.waveform = stages.waveform;
    request.attachments.sections = stages.analysis.sections;

    request.data = trackDataOf(options.input, err);
    auto& data = request.data;
    for (size_t s = 0; s < stages.labels.size(); ++s)
        data.stems[s].label = stages.labels[s];
    data.analysis.bpm = stages.analysis.grid.bpm;
    data.analysis.grid = gridOf(stages.analysis.grid);
    data.stemSource = stemSourceOf(stages.separation.source);
    // No events here: the analyze chain after the write makes them by rules v5 (AnalyzeFinish.h).
    return request;
}

constexpr int longestTitleBytes = 80;

juce::File keptRoot(const juce::File& home)
{
    return home.getChildFile(".local/share/a3-tunes/kept");
}

std::optional<juce::File> makeUniqueDir(const juce::File& pattern)
{
    auto path = pattern.getFullPathName().toStdString();
    if (::mkdtemp(path.data()) == nullptr)
        return std::nullopt;
    return juce::File(juce::String::fromUTF8(path.c_str()));
}

// <kept root>/<local time>-<title>-XXXXXX, or, without a usable HOME, <temp>/a3tunes-kept-XXXXXX;
// made by mkdtemp: unique and owner-only, as the root.
std::optional<juce::File> makeKeptDir(const juce::File& home, const juce::File& tempRoot, const juce::String& title)
{
    if (!usableHome(home))
        return makeUniqueDir(tempRoot.getChildFile("a3tunes-kept-XXXXXX"));
    const auto root = keptRoot(home);
    if (!root.createDirectory() || ::chmod(root.getFullPathName().toRawUTF8(), 0700) != 0)
        return std::nullopt;
    const auto stamp = juce::Time::getCurrentTime().formatted("%Y%m%d-%H%M%S");
    return makeUniqueDir(root.getChildFile(stamp + "-" + title + "-XXXXXX"));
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
        const auto result = run();
        // Written but not analysed is no failure of prepare: the set is there, its stems in it.
        if (result != exitOk && result != prepareNotAnalysed && environment.seams.onFailure)
            environment.seams.onFailure({lastError, serviceCode, stopRequested(), keptFolder,
                                         result == prepareStemsMissing ? setFile : juce::File()});
        return result;
    }

private:
    int run()
    {
        const auto output = outputFile();
        // A set of the one upload whose stems are missing is taken up again: its stems are added.
        stemsOnly = output.exists() && !options.force && !options.dryRun && !options.separatorTool
                    && oneupload::holdsOriginalOnly(output);
        if (output.exists() && !options.force && !options.dryRun && !stemsOnly)
            return fail(existsMessage(output));

        if (auto problem = checkOutDir(options.out); problem.isNotEmpty())
            return fail(problem);
        if (auto problem = checkInputShape(options.input); problem.isNotEmpty())
            return fail(problem);
        if (options.dryRun || options.separatorTool)
            return offline(output);
        return onServer(output);
    }

    // Ctrl-C in the program, the job's Cancel in the GUI.
    bool stopRequested() const
    {
        return environment.seams.shouldStop ? environment.seams.shouldStop() : interruptRequested();
    }

    // The dry run and --separator-tool: the cost from Tunes' own table, no server asked.
    int offline(const juce::File& output)
    {
        juce::String problem;
        const auto cost = estimateCost(options.input, options.models, problem);
        if (!cost)
            return fail(problem);
        out << describeCost(*cost) << "\n";
        if (cost->audioSeconds > longestTrackSeconds)
            return fail(tooLongMessage(cost->audioSeconds));
        if (options.dryRun)
        {
            if (output.exists() && !options.force)
                err << "a3tunes prepare: warning: " << existsMessage(output) << "\n";
            return exitOk;
        }
        return withSeparatorTool(output);
    }

    int withSeparatorTool(const juce::File& output)
    {
        juce::String problem;
        const auto tools = findTools(options, environment, problem);
        if (!tools)
            return fail(problem);
        const auto token = readToken(environment.variables, environment.home, problem);
        if (!token)
            return fail(problem);
        tokenValues = environmentFor(*token);

        return inWorkDir(output, [&](SeparationJob& job) {
            out << "separating the stems on Modal (set " << options.models << ")\n" << std::flush;
            job.separator = tools->separator;
            auto separation = separate(job, *token, runner);
            // The venv's record is the only version this path knows.
            separation.source.separatorVersion = tools->separatorVersion;
            return separation;
        });
    }

    // The server and its token, then what it serves, all before the paid upload.
    int onServer(const juce::File& output)
    {
        juce::String problem;
        const auto seconds = audioLengthSeconds(options.input, problem);
        if (!seconds)
            return fail(problem);
        if (*seconds > longestTrackSeconds)
            return fail(tooLongMessage(*seconds));

        const auto endpoint = resolveSeparationEndpoint(options.endpoint, environment.variables, environment.home, problem);
        if (!endpoint)
            return fail(problem);
        tokenValues.set(separationTokenEnvironmentKey, endpoint->token);
        const auto client = environment.seams.makeClient ? environment.seams.makeClient(*endpoint)
                                                         : makeHttpSeparationClient(*endpoint);
        const auto answer = client->info();
        if (const auto* error = std::get_if<ServiceError>(&answer))
        {
            serviceCode = error->code;
            return fail(serverMessage(*error));
        }
        const auto& info = std::get<ServiceInfo>(answer);
        const auto* set = info.findModelSet(options.models);
        if (set == nullptr)
            return fail(modelSetMissing(info, options.models));

        out << "separation server " << endpoint->toString() << ": image " << info.separatorVersion() << "\n"
            << describeModelSetLicences(*set) << "\n"
            << serviceCostLine(*seconds, *set, info) << "\n"
            << std::flush;

        if (stemsOnly)
        {
            setFile = output;
            out << output.getFullPathName() << " holds the original only: its stems are added\n";
        }
        out << "preparing on " << endpoint->baseUrl << " (set " << options.models
            << "): one upload; the grid and hot cues first, then the stems and 3D events\n" << std::flush;
        return oneUpload(output, *client);
    }

    // The one upload (OneUpload.h): the server's prepare job; stage 1 when its grid is in, stage 2 when it is done.
    int oneUpload(const juce::File& output, SeparationClient& client)
    {
        const auto workDir = makeWorkDir(environment.tempRoot);
        if (!workDir)
            return fail("cannot create a work dir in " + environment.tempRoot.getFullPathName());
        WorkDirGuard work(*workDir);
        guard = &work;
        const auto result = oneUploadIn(output, client, work.path());
        guard = nullptr;
        return result;
    }

    int oneUploadIn(const juce::File& output, SeparationClient& client, const juce::File& work)
    {
        // The key from the original while the server works; a set taken up again for its stems is not keyed here.
        if (!stemsOnly)
            keyJob = analyzekey::Background(keyPlace(), [this, input = options.input] {
                return analyzekey::readInputMono(input, [this] { return stopRequested(); });
            });
        PrepareJob job;
        job.input = options.input;
        job.workDir = work.getChildFile("stems");
        job.models = options.models;
        const auto outcome = client.prepareTrack(
            job, [this, &output](const analyze::Result& grid) { return stemsOnly ? juce::String() : stageOneGuarded(grid, output); },
            [this](const SeparationProgress& progress) { showProgress(progress); }, [this] { return stopRequested(); });
        if (!outcome.ok)
        {
            serviceCode = outcome.errorCode;
            const auto why = serverMessage({outcome.errorCode, outcome.error});
            return setFile != juce::File() ? stemsMissing(why) : fail(why);
        }

        Stages stages;
        stages.separation.ok = true;
        stages.separation.stems = outcome.stems;
        stages.separation.source = outcome.source;
        stages.labels = labelsOf(outcome.stems);
        // The stems are paid for: a failure from here on keeps them.
        leaveWorkDir();
        const auto result = stageTwoGuarded(stages, outcome.analysis);
        if (result == exitOk || result == prepareNotAnalysed || keepStemsSafely(stages, work))
            removeWorkDirAgain();
        return result;
    }

    juce::String stageOneGuarded(const analyze::Result& grid, const juce::File& output)
    {
        try
        {
            return stageOne(grid, output);
        }
        catch (const std::exception& e)
        {
            return "unexpected error while writing the set: " + juce::String(e.what());
        }
        catch (...)
        {
            return "unexpected error while writing the set";
        }
    }

    // Stage 1: the set with the original alone, the server's grid, its analysis and hot cues, placed where it goes
    // (placeSet), keyed (the detection that ran on the input beside the job), then enriched.
    juce::String stageOne(const analyze::Result& grid, const juce::File& output)
    {
        enterStage("write");
        if (stopRequested())
            return "interrupted";
        // Checked again: the upload takes minutes, and someone may have written the file meanwhile.
        if (output.exists() && !options.force)
            return existsMessage(output);
        if (!options.out.createDirectory())
            return "cannot create " + options.out.getFullPathName();
        out << "grid: " << juce::String(grid.bpm, 2) << " BPM from the server; writing " << output.getFullPathName()
            << " (the original; the stems follow)\n" << std::flush;
        if (const auto problem = oneupload::writeOriginalOnlySet(options.input, output, trackDataOf(options.input, err), grid);
            problem.isNotEmpty())
            return problem;
        for (const auto& warning : grid.warnings)
            out << "  warning: " << warning << "\n";

        auto placed = output;
        if (environment.seams.placeSet)
        {
            juce::String why;
            const auto moved = environment.seams.placeSet(output, why);
            if (!moved)
                return "written, but not put into the library: " + why;
            placed = *moved;
        }
        setFile = placed;
        out << "wrote " << setFile.getFullPathName() << " (original, grid, hot cues)\n" << std::flush;
        keyStageOne();
        enrichStageOne();
        return {};
    }

    // Never fails stage 1: a key the set holds by now stays, a failure is a line.
    void keyStageOne()
    {
        if (!keyJob.running() || stopRequested())
            return;
        const auto keyed = keyJob.finish(setFile);
        if (const auto line = keyed.line(); line.isNotEmpty())
            out << setFile.getFileName() << ": " << line << "\n" << std::flush;
    }

    void enrichStageOne()
    {
        const auto place = enrichPlace();
        if (!place.enabled || stopRequested())
            return;
        enterStage("enrich");
        const auto enriched = enrichset::enrichSet(setFile, place, [this] { return stopRequested(); });
        if (const auto line = enriched.line(); line.isNotEmpty())
            out << setFile.getFileName() << ": " << line << "\n";
        if (enriched.noToken)
            out << enrichset::noTokenHint << "\n";
        out << std::flush;
        if (environment.seams.onEnriched)
            environment.seams.onEnriched(enriched);
    }

    int stageTwoGuarded(const Stages& stages, const analyze::Result& analysis)
    {
        try
        {
            return stageTwo(stages, analysis);
        }
        catch (const std::exception& e)
        {
            return stemsMissing("unexpected error while adding the stems: " + juce::String(e.what()));
        }
        catch (...)
        {
            return stemsMissing("unexpected error while adding the stems");
        }
    }

    // Stage 2: the stems into the set, then its waveform, sections, final analysis and 3D events.
    int stageTwo(const Stages& stages, const analyze::Result& analysis)
    {
        stage = "stems";
        oneupload::StemsToAdd add{stages.separation.stems, stages.labels, stages.separation.source, analysis};
        const auto two = oneupload::addStemsAndFinish(setFile, add, environment.seams.addStems,
                                                      [this] { return stopRequested(); }, environment.seams.onStage);
        if (!two.stemsAdded)
            return stemsMissing(two.problem);
        out << "added the 4 stems to " << setFile.getFullPathName() << "\n";
        if (two.eventsLine.isNotEmpty())
            out << "3D events: " << two.eventsLine << "\n";
        out << std::flush;
        if (two.finished)
            return exitOk;
        err << "a3tunes prepare: " << setFile.getFullPathName() << " has its stems but is not finished: "
            << redactValues(two.problem, tokenValues) << "\n";
        return prepareNotAnalysed;
    }

    // Stage 1's set is there, its stems are not: the track plays as its original, with grid and cues.
    int stemsMissing(const juce::String& why)
    {
        lastError = redactValues(stopRequested() ? juce::String("interrupted") : why, tokenValues);
        err << "a3tunes prepare: " << setFile.getFullPathName() << ": stems missing: " << lastError << "\n"
            << "  the set plays as its original (grid and hot cues are in it); a3tunes prepare "
            << options.input.getFullPathName().quoted() << " --out " << setFile.getParentDirectory().getFullPathName().quoted()
            << " again adds the stems (your changes stay)\n";
        return prepareStemsMissing;
    }

    // One line per stage of the separation and per new word from the server; onStage hears the
    // stages. Upload and download fractions are not printed: a line per chunk says nothing.
    void showProgress(const SeparationProgress& progress)
    {
        if (progress.stage != separationStage && environment.seams.onStage)
            environment.seams.onStage(progress.stage);
        if (progress.stage == separationStage && progress.detail == separationDetail)
            return;
        separationStage = progress.stage;
        separationDetail = progress.detail;
        out << "  " << progress.stage;
        if (progress.detail.isNotEmpty())
            out << ": " << progress.detail;
        out << "\n" << std::flush;
    }

    int inWorkDir(const juce::File& output, const std::function<SeparationResult(SeparationJob&)>& separateStems)
    {
        const auto workDir = makeWorkDir(environment.tempRoot);
        if (!workDir)
            return fail("cannot create a work dir in " + environment.tempRoot.getFullPathName());
        WorkDirGuard work(*workDir);
        guard = &work;
        const auto result = runStages(separateStems, work.path(), output);
        guard = nullptr;
        return result;
    }

    int runStages(const std::function<SeparationResult(SeparationJob&)>& separateStems, const juce::File& work,
                  const juce::File& output)
    {
        Stages stages;
        SeparationJob job;
        job.input = options.input;
        job.workDir = work.getChildFile("stems");
        job.models = options.models;
        stages.separation = separateStems(job);
        if (!stages.separation.ok)
            return fail(stages.separation.error);
        stages.labels = labelsOf(stages.separation.stems);

        // From here on the stems are paid for: a failure keeps them instead of throwing them away.
        // The work dir now holds paid stems: nothing that throws or fails from here on may delete
        // it. It goes again only after a success, or once every stem is kept elsewhere.
        leaveWorkDir();
        const auto result = afterSeparationGuarded(output, stages);
        if (result == exitOk || result == prepareNotAnalysed || keepStemsSafely(stages, work))
            removeWorkDirAgain();
        return result;
    }

    // keepStems, with anything it throws turned into an INCOMPLETE message; the work dir stays.
    bool keepStemsSafely(const Stages& stages, const juce::File& work)
    {
        try
        {
            return keepStems(stages, work);
        }
        catch (...)
        {
            err << "a3tunes prepare: INCOMPLETE: keeping the separated stems (already paid for) failed with an "
                << "unexpected error; the stems not yet moved are still in " << work.getFullPathName() << "\n";
            if (keptFolder != juce::File())
                err << "  the stems moved before that are in " << keptFolder.getFullPathName() << "\n";
            err << "  move them somewhere safe; a3tunes leaves both folders alone.\n";
            return false;
        }
    }

    // An exception from a stage (a library, an allocation) must still end in keepStems.
    int afterSeparationGuarded(const juce::File& output, Stages& stages)
    {
        try
        {
            return afterSeparation(output, stages);
        }
        catch (const std::exception& e)
        {
            return fail("unexpected error in the " + stage + " stage: " + juce::String(e.what()));
        }
        catch (...)
        {
            return fail("unexpected error in the " + stage + " stage");
        }
    }

    int afterSeparation(const juce::File& output, Stages& stages)
    {
        enterStage("analysis");
        out << "analysing tempo and sections\n" << std::flush;
        stages.analysis = runAnalysis(stages.separation.stems, stages.labels, [this] { return stopRequested(); });
        if (!stages.analysis.ok)
            return fail(stages.analysis.error);
        out << "grid: " << juce::String(stages.analysis.grid.bpm, 2) << " BPM\n";

        enterStage("waveform");
        juce::String problem;
        const auto& stems = stages.separation.stems;
        auto waveform = computeWaveform({options.input, stems[0], stems[1], stems[2], stems[3]},
                                        defaultColumnsPerSecond, problem);
        if (!waveform)
            return fail(problem);
        stages.waveform = std::move(*waveform);

        enterStage("write");
        return write(output, stages);
    }

    // The chain's last step, as the GUI runs it: the token as `a3tunes enrich` reads it, the vocabulary the GUI keeps.
    enrichset::Place enrichPlace() const
    {
        if (environment.seams.enrich)
            return *environment.seams.enrich;
        enrichset::Place place;
        place.enabled = options.enrich;
        place.environment = environment.variables;
        place.home = environment.home;
        if (environment.home != juce::File())
            place.vocabularyFile = enrichset::defaultVocabularyFile(environment.home);
        place.makeTransport = environment.seams.makeLookupTransport;
        place.wait = environment.seams.lookupWait;
        return place;
    }

    // The key step: libKeyFinder where this build has it (or the seam's), unless --no-key.
    analyzekey::Place keyPlace() const
    {
        if (!options.key)
            return {};
        return environment.seams.key ? *environment.seams.key : analyzekey::libKeyFinderPlace();
    }

    // The ANALYZE chain on the written set, the library's own (AnalyzeFinish.h). The set stays whatever
    // happens here: its stems are paid for and in it, and `a3tunes analyze` finishes it later.
    int analyzeWritten(const juce::File& output)
    {
        stage = "analyze";
        const analyzefinish::Server server{options.endpoint, environment.variables, environment.home,
                                           environment.seams.makeClient, enrichPlace(), keyPlace()};
        const auto analysed = analyzefinish::analyzeAndFinish(
            output, server, false, [this] { return stopRequested(); }, environment.seams.onStage, out, err);
        if (analysed.enriched.noToken)
            out << enrichset::noTokenHint << "\n" << std::flush;
        if (analysed.ok)
            return exitOk;
        err << "a3tunes prepare: " << output.getFullPathName() << " is written but not analysed: "
            << redactValues(analysed.problem, tokenValues) << "\n"
            << "  a3tunes analyze " << output.getFullPathName().quoted() << " finishes it (analysis, 3D events, hot cues)\n";
        return prepareNotAnalysed;
    }

    // --out is made only now, so a run that fails earlier leaves no folder behind.
    int write(const juce::File& output, const Stages& stages)
    {
        if (stopRequested())
            return fail("interrupted");
        // Checked again: the run takes minutes, and someone may have written the file meanwhile.
        if (output.exists() && !options.force)
            return fail(existsMessage(output));
        const auto outWasThere = options.out.isDirectory();
        if (!options.out.createDirectory())
            return fail("cannot create " + options.out.getFullPathName());

        out << "writing " << output.getFullPathName() << "\n" << std::flush;
        const auto written = a3t::writeTrack(writeRequestOf(options, output, stages, err));
        if (!written.ok)
        {
            if (!outWasThere && options.out.getNumberOfChildFiles(juce::File::findFilesAndDirectories) == 0)
                options.out.deleteFile();
            return fail("writing " + output.getFullPathName() + " failed: " + written.error);
        }
        out << "wrote " << output.getFullPathName() << " (4 stems)\n" << std::flush;
        return options.analyze ? analyzeWritten(output) : exitOk;
    }

    // After an interrupt the stage's own error (a killed tool, an aborted analysis) is a symptom.
    int fail(const juce::String& message)
    {
        lastError = redactValues(stopRequested() ? juce::String("interrupted") : message, tokenValues);
        err << "a3tunes prepare: " << lastError << "\n";
        return exitFailure;
    }

    void enterStage(const juce::String& name)
    {
        stage = name;
        if (environment.seams.onStage)
            environment.seams.onStage(name);
    }

    // Moves the separated stems into a kept folder of their own, named so StemDeck groups them as
    // one set, with a note on what failed. Paid work is never deleted: a stem that cannot be moved,
    // or no kept folder at all, leaves the work dir in place. Kept folders are never removed.
    // true when every stem was moved and kept.txt written: only then may the work dir go.
    bool keepStems(const Stages& stages, const juce::File& work)
    {
        if (environment.seams.onStage)
            environment.seams.onStage("keep");
        const auto title = truncateUtf8(juce::File::createLegalFileName(options.input.getFileNameWithoutExtension()),
                                        longestTitleBytes);
        const auto folder = makeKeptDir(environment.home, environment.tempRoot, title);
        if (!folder)
        {
            err << "a3tunes prepare: INCOMPLETE: no folder could be made to keep the separated stems (already paid for); "
                << "they are still in " << work.getFullPathName() << "\n"
                << "  move them somewhere safe; a3tunes leaves that folder alone.\n";
            return false;
        }
        keptFolder = *folder;

        const auto& move = environment.seams.moveFile ? environment.seams.moveFile : moveStem;
        const auto& stems = stages.separation.stems;
        juce::StringArray notMoved;
        for (size_t s = 0; s < stems.size(); ++s)
        {
            auto target = folder->getChildFile(title + " - " + juce::String((int)s + 1) + " - " + stages.labels[s] + ".flac");
            if (!move(stems[s], target))
                notMoved.add(juce::String((int)s + 1));
        }
        juce::String incomplete;
        if (!notMoved.isEmpty())
        {
            incomplete = "INCOMPLETE: stems " + notMoved.joinIntoString(", ") + " were not moved, still in "
                       + work.getFullPathName();
        }
        const auto noted = writeKeptNote(*folder, stages, incomplete);

        err << "a3tunes prepare: the separated stems (already paid for) are kept in " << folder->getFullPathName() << "\n";
        if (incomplete.isNotEmpty())
            err << "  " << incomplete << "\n";
        if (!noted)
            err << "  kept.txt could not be written there; this message is the only record\n";
        err << "  next step: fix the cause above and run a3tunes prepare again (it separates again, billed again),\n"
            << "  or copy that folder into StemDeck's library, where the four stems play as one set.\n"
            << "  a3tunes never deletes kept folders; remove it by hand when it is no longer needed.\n";
        return notMoved.isEmpty() && noted;
    }

    void leaveWorkDir()
    {
        if (guard != nullptr)
            guard->release();
    }

    void removeWorkDirAgain()
    {
        if (guard != nullptr)
            guard->rearm();
    }

    bool writeKeptNote(const juce::File& folder, const Stages& stages, const juce::String& incomplete) const
    {
        const auto& source = stages.separation.source;
        juce::String note;
        note << "Stems kept by a3tunes prepare after a failure; nothing deletes this folder.\n";
        if (incomplete.isNotEmpty())
            note << incomplete << "\n";
        note << "input: " << options.input.getFullPathName() << "\n"
             << "model set: " << source.modelSet << "\n"
             << "separator version: " << (source.separatorVersion.isNotEmpty() ? source.separatorVersion : "unknown") << "\n"
             << "separated at: " << source.createdAt << "\n"
             << "failed at stage: " << stage << "\n"
             << "error: " << lastError << "\n";
        return folder.getChildFile("kept.txt").replaceWithText(note, false, false, "\n");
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
    bool stemsOnly = false; // the output holds stage 1's set already: only its stems are added
    juce::File setFile;     // stage 1's set, where it is (placed), once written
    std::ostream& out;
    std::ostream& err;
    juce::StringPairArray tokenValues;
    juce::String separationStage, separationDetail; // what showProgress printed last
    juce::String stage;     // the stage running after the separation, for the kept note
    juce::String lastError; // what fail() said last
    juce::String serviceCode; // the server's or the client's code of the failure, if it came from there
    WorkDirGuard* guard = nullptr; // set while the stages run
    // The one upload's key step, running beside the server's job; last, so it is waited for before the rest goes.
    analyzekey::Background keyJob;
    juce::File keptFolder;         // once keepStems has made it
};
} // namespace

PrepareEnvironment processPrepareEnvironment()
{
    // An unset or relative HOME is no home: juce would make one up from the working directory.
    const auto home = juce::SystemStats::getEnvironmentVariable("HOME", {});
    return {processEnvironment(), home.startsWithChar('/') ? juce::File(home) : juce::File(),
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

namespace
{
// Copies `from` to the new file `to` and syncs it; false (and `to` removed) on any short write.
bool copySynced(const juce::File& from, const juce::File& to)
{
    const int in = ::open(from.getFullPathName().toRawUTF8(), O_RDONLY | O_CLOEXEC);
    if (in < 0)
        return false;
    const int out = ::open(to.getFullPathName().toRawUTF8(), O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC, 0600);
    if (out < 0)
    {
        ::close(in);
        return false;
    }
    struct stat sourceInfo {};
    bool ok = ::fstat(in, &sourceInfo) == 0 && ::fchmod(out, sourceInfo.st_mode & 0777) == 0;
    char buffer[1 << 16];
    for (;;)
    {
        const auto n = ::read(in, buffer, sizeof buffer);
        if (n == 0)
            break;
        if (n < 0 && errno == EINTR)
            continue;
        if (n < 0)
        {
            ok = false;
            break;
        }
        for (ssize_t done = 0; done < n;)
        {
            const auto w = ::write(out, buffer + done, (size_t)(n - done));
            if (w < 0 && errno == EINTR)
                continue;
            if (w <= 0)
            {
                ok = false;
                break;
            }
            done += w;
        }
        if (!ok)
            break;
    }
    ok = ok && ::fsync(out) == 0;
    ok = ::close(out) == 0 && ok;
    ::close(in);
    if (!ok)
        ::unlink(to.getFullPathName().toRawUTF8());
    return ok;
}
// The new directory entry is on disk too, not only the file's data.
bool syncDirectory(const juce::File& dir)
{
    const int fd = ::open(dir.getFullPathName().toRawUTF8(), O_RDONLY | O_DIRECTORY | O_CLOEXEC);
    if (fd < 0)
        return false;
    const bool ok = ::fsync(fd) == 0;
    ::close(fd);
    return ok;
}
} // namespace

bool moveStem(const juce::File& from, const juce::File& to)
{
    if (::rename(from.getFullPathName().toRawUTF8(), to.getFullPathName().toRawUTF8()) == 0)
        return true;
    if (errno != EXDEV)
        return false;
    // Another file system (/tmp on tmpfs, the kept folder on disk): the source goes only once the
    // copy is on disk and as long as it.
    if (!copySynced(from, to))
        return false;
    if (to.getSize() != from.getSize() || !syncDirectory(to.getParentDirectory()))
    {
        to.deleteFile();
        return false;
    }
    return ::unlink(from.getFullPathName().toRawUTF8()) == 0;
}

juce::String truncateUtf8(const juce::String& text, int maxBytes)
{
    juce::String result;
    int bytes = 0;
    for (auto p = text.getCharPointer(); !p.isEmpty(); ++p)
    {
        const auto c = *p;
        const auto needed = (int)juce::CharPointer_UTF8::getBytesRequiredFor(c);
        if (bytes + needed > maxBytes)
            break;
        bytes += needed;
        result += juce::String::charToString(c);
    }
    return result;
}

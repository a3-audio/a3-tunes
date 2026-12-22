// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "AnalyzeCommand.h"

#include "AddWaveform.h"
#include "AnalyzeFinish.h"
#include "AnalyzeStore.h"

#include <a3t/Audio.h>
#include <a3t/Reader.h>

#include <juce_audio_formats/juce_audio_formats.h>

#include <map>
#include <optional>
#include <ostream>

namespace
{
constexpr int exitOk = 0;
constexpr int exitFailure = 2;
constexpr int originalTrack = 0;
constexpr int pairChannels = 2;
constexpr int uploadBits = 16; // beats and events need no more; it keeps the 8-channel upload small
constexpr int blockFrames = 8192;

// The server's ROLE_OF_STEM (a3-stem-separator analysis/track.py, api-v1.md 3.10): every name an analysis
// of stems takes, and the role it stands for. One stem per role.
const std::map<juce::String, juce::String>& roleOfStem()
{
    static const std::map<juce::String, juce::String> roles{{"low", "bass"},     {"bass", "bass"},   {"tops", "drums"},
                                                            {"drums", "drums"}, {"music", "music"}, {"other", "music"},
                                                            {"vocals", "vocals"}};
    return roles;
}

// The stem creator's bus order (stem 1 drums, 2 bass, 3 other, 4 vocals): the separator's naming.STEM_NAMES
// and a3-analysis's StemRoles default, for a set whose labels and model set name no role.
const juce::StringArray& busOrderNames()
{
    static const juce::StringArray names{"drums", "bass", "other", "vocals"};
    return names;
}

bool coversEveryRole(const juce::StringArray& names)
{
    if (names.size() != a3t::numStems)
        return false;
    juce::StringArray roles;
    for (const auto& name : names)
    {
        const auto role = roleOfStem().find(name);
        if (role == roleOfStem().end())
            return false;
        roles.addIfNotAlreadyThere(role->second);
    }
    return roles.size() == names.size();
}

// Each decoder becomes one stereo pair of `writer`, in order; a mono track fills both channels of its
// pair, a shorter one ends in silence.
juce::String writePairs(std::vector<std::unique_ptr<a3t::TrackDecoder>>& decoders, juce::AudioFormatWriter& writer,
                        const std::function<bool()>& cancelled)
{
    const auto channels = (int) decoders.size() * pairChannels;
    juce::AudioBuffer<float> pairs(channels, blockFrames), piece;
    const auto longest = (juce::int64) a3t::maxCountedSeconds * decoders.front()->sampleRate();
    for (juce::int64 done = 0; done < longest; done += blockFrames)
    {
        if (cancelled())
            return "interrupted";
        pairs.clear();
        int frames = 0;
        for (size_t d = 0; d < decoders.size(); ++d)
        {
            auto& decoder = *decoders[d];
            piece.setSize(decoder.channels(), blockFrames, false, false, true);
            const auto got = decoder.read(piece.getArrayOfWritePointers(), blockFrames);
            if (decoder.failed())
                return "a track does not decode";
            for (int channel = 0; channel < pairChannels; ++channel)
                pairs.copyFrom((int) d * pairChannels + channel, 0, piece, std::min(channel, decoder.channels() - 1), 0, got);
            frames = std::max(frames, got);
        }
        if (frames == 0)
            return {};
        for (int channel = 0; channel < channels; ++channel)
            juce::FloatVectorOperations::clip(pairs.getWritePointer(channel), pairs.getReadPointer(channel), -1.0f, 1.0f, frames);
        if (!writer.writeFromAudioSampleBuffer(pairs, 0, frames))
            return "cannot write the upload";
    }
    return {};
}

// What goes up for a file: its four stems as 8 channels, or (a file of the original alone) the original.
enum class Upload { stems, original };

std::optional<Upload> uploadFor(const a3t::TrackLayout& layout)
{
    if (layout.audioTracks == 1 + a3t::numStems)
        return Upload::stems;
    if (layout.audioTracks == 1)
        return Upload::original;
    return std::nullopt;
}

std::vector<int> tracksOf(Upload upload)
{
    if (upload == Upload::original)
        return {originalTrack};
    std::vector<int> stems;
    for (int stem = 1; stem <= a3t::numStems; ++stem)
        stems.push_back(stem);
    return stems;
}

struct FileTally
{
    int analysed = 0, skipped = 0, refused = 0, failed = 0;
    bool interrupted = false;
    // the 3D-events check (analyzefinish::checkEvents) on every analysed or skipped file
    int eventsAdded = 0, eventsPresent = 0, eventsNoneToMake = 0, eventsCannot = 0, eventsNotMade = 0;
};

// The 3D-events check on one file, its status on a line of its own ("  x.a3mkv: events added"), counted.
void checkFileEvents(const juce::File& file, bool skipped, const std::function<bool()>& cancelled, FileTally& tally,
                     std::ostream& out)
{
    using State = analyzefinish::EventsCheck::State;
    const auto check = analyzefinish::checkEvents(file, cancelled);
    switch (check.state)
    {
        case State::added: ++tally.eventsAdded; break;
        case State::present: ++tally.eventsPresent; break;
        case State::noneToMake: ++tally.eventsNoneToMake; break;
        case State::noStems:
        case State::noGrid: ++tally.eventsCannot; break;
        case State::notMade: ++tally.eventsNotMade; break;
    }
    out << "  " << file.getFileName() << ": " << check.status(skipped) << "\n" << std::flush;
}

void printLine(std::ostream& out, const char* word, const juce::File& file, const juce::String& detail)
{
    out << word << "  " << file.getFullPathName();
    if (detail.isNotEmpty())
        out << "  (" << detail << ")";
    out << "\n" << std::flush;
}

juce::String describe(const AnalyzeOutcome& outcome)
{
    int confident = 0;
    for (const auto& event : outcome.result.events)
        confident += event.confidence >= 0.5 ? 1 : 0;
    juce::String detail;
    detail << outcome.result.events.size() << " events (" << confident << " at confidence >= 0.5), "
           << outcome.result.cues.size() << " cues, " << juce::String(outcome.result.bpm, 1) << " bpm";
    if (outcome.gpuSeconds)
        detail << ", GPU " << juce::String(*outcome.gpuSeconds, 1) << " s";
    return detail;
}

// What is left to do on one file before the server is asked: refused, skipped, or to analyse.
enum class Plan { analyse, skip, refuse };

Plan planFor(const juce::File& file, bool force, juce::String& why)
{
    const auto opened = a3t::openTrack(file);
    if (opened.status != a3t::Status::ok)
    {
        why = opened.error.isNotEmpty() ? opened.error : juce::String("not a readable .a3mkv");
        return Plan::refuse;
    }
    if (!uploadFor(opened.layout))
    {
        why = "neither a five-track file (original and four stems) nor an original alone";
        return Plan::refuse;
    }
    // Four stems under only the prepare job's grid ("complete": false): the final analysis never came, so it is asked.
    const auto stored = analyzestore::read(opened.data);
    const auto onlyTheGrid = stored && !stored->complete && *uploadFor(opened.layout) == Upload::stems;
    if (!force && stored && !onlyTheGrid)
    {
        why = "already analysed; --force analyses it again";
        return Plan::skip;
    }
    return Plan::analyse;
}

class LibraryRun
{
public:
    LibraryRun(SeparationClient& c, const ServiceInfo& i, const std::function<bool()>& stop, std::ostream& o)
        : client(c), info(i), cancelled(stop), out(o)
    {
    }

    void analyse(const juce::File& file)
    {
        const auto opened = a3t::openTrack(file);
        const auto upload = uploadFor(opened.layout);
        if (opened.status != a3t::Status::ok || !upload)
            return finish(file, "refused", "the file changed since it was planned");

        juce::StringArray stems;
        if (*upload == Upload::stems)
            stems = analyzeStemNames(labelsOf(opened.data), modelSetStemsOf(opened.data));
        juce::TemporaryFile audio(".flac");
        out << "  " << (stems.isEmpty() ? "the original of " : "the four stems of ") << file.getFileName()
            << (stems.isEmpty() ? "" : " (" + stems.joinIntoString(", ") + ")") << "\n" << std::flush;
        if (const auto problem = renderAnalyzeUpload(file, tracksOf(*upload), audio.getFile(), cancelled); problem.isNotEmpty())
            return finish(file, problem == "interrupted" ? "interrupted" : "refused", problem);

        stage.clear();
        const auto outcome = client.analyze(audio.getFile(), stems, [this](const SeparationProgress& p) { show(p); }, cancelled);
        if (!outcome.ok)
            return finish(file, outcome.errorCode == serviceerror::cancelled ? "interrupted" : "failed",
                          outcome.error + " (" + outcome.errorCode + ")");
        if (const auto problem = analyzestore::store(file, outcome.result); problem.isNotEmpty())
            return finish(file, "failed", problem);
        finish(file, "ok", describe(outcome));
        for (const auto& warning : outcome.result.warnings)
            out << "  warning: " << warning << "\n" << std::flush;
    }

    void finish(const juce::File& file, const char* word, const juce::String& detail)
    {
        const juce::String w(word);
        if (w == "ok")
            ++tally.analysed;
        else if (w == "skipped")
            ++tally.skipped;
        else if (w == "refused")
            ++tally.refused;
        else if (w == "interrupted")
            tally.interrupted = true;
        else
            ++tally.failed;
        printLine(out, word, file, detail);
    }

    FileTally tally;

private:
    static std::array<juce::String, a3t::numStems> labelsOf(const a3t::A3tData& data)
    {
        std::array<juce::String, a3t::numStems> labels;
        for (size_t s = 0; s < labels.size(); ++s)
            labels[s] = data.stems[s].label;
        return labels;
    }

    // The bus-order names of the model set the file's stems were separated with, when this server offers it.
    juce::StringArray modelSetStemsOf(const a3t::A3tData& data) const
    {
        if (!data.stemSource || !data.stemSource->modelSet)
            return {};
        const auto* set = info.findModelSet(*data.stemSource->modelSet);
        return set != nullptr ? set->stems : juce::StringArray();
    }

    // One line per stage and per new word from the server, as prepare prints a separation.
    void show(const SeparationProgress& progress)
    {
        const auto line = progress.stage + (progress.detail.isNotEmpty() ? ": " + progress.detail : juce::String());
        if (line == stage)
            return;
        stage = line;
        out << "  " << line << "\n" << std::flush;
    }

    SeparationClient& client;
    const ServiceInfo& info;
    const std::function<bool()>& cancelled;
    std::ostream& out;
    juce::String stage;
};

void printSummary(std::ostream& out, const FileTally& tally, bool checkedEvents)
{
    out << tally.analysed << " analysed, " << tally.skipped << " skipped, " << tally.refused << " refused, " << tally.failed
        << " failed" << (tally.interrupted ? ", interrupted" : "") << "\n";
    if (checkedEvents)
        out << "3D events: " << tally.eventsAdded << " added, " << tally.eventsPresent << " present, "
            << tally.eventsNoneToMake << " none to make, " << tally.eventsCannot << " without stems or grid, "
            << tally.eventsNotMade << " not made\n";
}

int exitFor(const FileTally& tally)
{
    return tally.refused == 0 && tally.failed == 0 && tally.eventsNotMade == 0 && !tally.interrupted ? exitOk
                                                                                                     : exitFailure;
}
} // namespace

juce::String renderAnalyzeUpload(const juce::File& a3mkv, const std::vector<int>& tracks, const juce::File& out,
                                 const std::function<bool()>& cancelled)
{
    std::vector<std::unique_ptr<a3t::TrackDecoder>> decoders;
    for (const auto track : tracks)
    {
        auto decoder = a3t::TrackDecoder::open(a3mkv, track);
        if (decoder == nullptr || decoder->channels() < 1)
            return "track " + juce::String(track) + " does not open";
        if (!decoders.empty() && decoder->sampleRate() != decoders.front()->sampleRate())
            return "the tracks differ in sample rate";
        decoders.push_back(std::move(decoder));
    }
    if (decoders.empty())
        return "no track to upload";

    out.deleteFile();
    juce::String problem;
    {
        std::unique_ptr<juce::OutputStream> stream(out.createOutputStream().release());
        if (stream == nullptr)
            return "cannot create " + out.getFullPathName();
        juce::FlacAudioFormat flac;
        const auto options = juce::AudioFormatWriterOptions{}
                                 .withSampleRate(decoders.front()->sampleRate())
                                 .withNumChannels((int) decoders.size() * pairChannels)
                                 .withBitsPerSample(uploadBits);
        auto writer = flac.createWriterFor(stream, options);
        if (writer == nullptr)
            return "cannot write FLAC to " + out.getFullPathName();
        problem = writePairs(decoders, *writer, cancelled);
    }
    if (problem.isNotEmpty())
        out.deleteFile();
    return problem;
}

juce::StringArray analyzeStemNames(const std::array<juce::String, 4>& labels, const juce::StringArray& modelSetStems)
{
    juce::StringArray named;
    for (const auto& label : labels)
        named.add(label.trim().toLowerCase());
    if (coversEveryRole(named))
        return named;
    if (coversEveryRole(modelSetStems))
        return modelSetStems;
    return busOrderNames();
}

int analyzeLibrary(const AnalyzeOptions& options, const juce::StringPairArray& environment, const juce::File& home,
                   const SeparationClientFactory& makeClient, const std::function<bool()>& cancelled, std::ostream& out,
                   std::ostream& err)
{
    juce::Array<juce::File> files;
    if (options.target.isDirectory())
        files = findA3mkvFiles(options.target);
    else if (options.target.existsAsFile())
        files.add(options.target);
    else
    {
        err << "a3tunes analyze: " << options.target.getFullPathName() << " is neither a file nor a folder\n";
        return exitFailure;
    }

    FileTally early;
    juce::Array<juce::File> toAnalyse;
    for (const auto& file : files)
    {
        juce::String why;
        switch (planFor(file, options.force, why))
        {
            case Plan::analyse: toAnalyse.add(file); break;
            case Plan::skip:
                ++early.skipped;
                printLine(out, "skipped", file, why);
                if (options.checkEvents && !cancelled())
                    checkFileEvents(file, true, cancelled, early, out);
                break;
            case Plan::refuse: ++early.refused; printLine(out, "refused", file, why); break;
        }
    }
    if (toAnalyse.isEmpty())
    {
        printSummary(out, early, options.checkEvents);
        return exitFor(early);
    }

    juce::String problem;
    const auto endpoint = resolveSeparationEndpoint(options.endpoint, environment, home, problem);
    if (!endpoint)
    {
        err << "a3tunes analyze: " << problem << "\n";
        return exitFailure;
    }
    const auto client = makeClient ? makeClient(*endpoint) : makeHttpSeparationClient(*endpoint);
    const auto answer = client->info();
    if (const auto* error = std::get_if<ServiceError>(&answer))
    {
        err << "a3tunes analyze: " << error->message << " (" << error->code << ")\n";
        return exitFailure;
    }
    const auto& info = std::get<ServiceInfo>(answer);
    if (const auto refused = checkCompatible(info))
    {
        err << "a3tunes analyze: " << refused->message << "\n";
        return exitFailure;
    }
    out << "separation server " << endpoint->toString() << ": image " << info.separatorVersion() << "; "
        << toAnalyse.size() << (toAnalyse.size() == 1 ? " file" : " files")
        << " to analyse (GPU time is billed by the server; Tunes has no estimate for the analyze job)\n"
        << std::flush;

    LibraryRun run(*client, info, cancelled, out);
    run.tally = early;
    for (const auto& file : toAnalyse)
    {
        if (cancelled())
        {
            run.tally.interrupted = true;
            break;
        }
        const auto analysedBefore = run.tally.analysed;
        run.analyse(file);
        if (run.tally.interrupted)
            break;
        if (options.checkEvents && run.tally.analysed > analysedBefore && !cancelled())
            checkFileEvents(file, false, cancelled, run.tally, out);
    }
    printSummary(out, run.tally, options.checkEvents);
    return exitFor(run.tally);
}

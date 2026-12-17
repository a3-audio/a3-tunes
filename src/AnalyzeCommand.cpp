// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "AnalyzeCommand.h"

#include "A3mkvInfo.h"
#include "AddWaveform.h"
#include "AnalyzeStore.h"

#include <a3t/Audio.h>
#include <a3t/Reader.h>

#include <juce_audio_formats/juce_audio_formats.h>

#include <ostream>

namespace
{
constexpr int exitOk = 0;
constexpr int exitFailure = 2;
constexpr int stemTracks = 4;
constexpr int mixChannels = 2;
constexpr int mixBits = 16; // beats and events need no more; it keeps the upload small
constexpr int blockFrames = 8192;

juce::String mixStems(std::vector<std::unique_ptr<a3t::TrackDecoder>>& decoders, juce::AudioFormatWriter& writer,
                      const std::function<bool()>& cancelled)
{
    juce::AudioBuffer<float> mix(mixChannels, blockFrames), piece;
    const auto longest = (juce::int64) a3t::maxCountedSeconds * decoders.front()->sampleRate();
    for (juce::int64 done = 0; done < longest; done += blockFrames)
    {
        if (cancelled())
            return "interrupted";
        mix.clear();
        int frames = 0;
        for (auto& decoder : decoders)
        {
            piece.setSize(decoder->channels(), blockFrames, false, false, true);
            const auto got = decoder->read(piece.getArrayOfWritePointers(), blockFrames);
            if (decoder->failed())
                return "a stem does not decode";
            for (int channel = 0; channel < mixChannels; ++channel)
                mix.addFrom(channel, 0, piece, std::min(channel, decoder->channels() - 1), 0, got);
            frames = std::max(frames, got);
        }
        if (frames == 0)
            return {};
        for (int channel = 0; channel < mixChannels; ++channel)
            juce::FloatVectorOperations::clip(mix.getWritePointer(channel), mix.getReadPointer(channel), -1.0f, 1.0f, frames);
        if (!writer.writeFromAudioSampleBuffer(mix, 0, frames))
            return "cannot write the mix";
    }
    return {};
}

struct FileTally
{
    int analysed = 0, skipped = 0, refused = 0, failed = 0;
    bool interrupted = false;
};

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
    if (!readA3mkvInfo(file).fiveTrack)
    {
        why = "not a five-track file (original and four stems)";
        return Plan::refuse;
    }
    if (!force && analyzestore::read(opened.data))
    {
        why = "already analysed; --force analyses it again";
        return Plan::skip;
    }
    return Plan::analyse;
}

class LibraryRun
{
public:
    LibraryRun(SeparationClient& c, const std::function<bool()>& stop, std::ostream& o) : client(c), cancelled(stop), out(o) {}

    void analyse(const juce::File& file)
    {
        juce::TemporaryFile mix(".flac");
        out << "  mixing the stems of " << file.getFileName() << "\n" << std::flush;
        if (const auto problem = renderStemMix(file, mix.getFile(), cancelled); problem.isNotEmpty())
            return finish(file, problem == "interrupted" ? "interrupted" : "refused", problem);

        stage.clear();
        const auto outcome = client.analyze(mix.getFile(), [this](const SeparationProgress& p) { show(p); }, cancelled);
        if (!outcome.ok)
            return finish(file, outcome.errorCode == serviceerror::cancelled ? "interrupted" : "failed",
                          outcome.error + " (" + outcome.errorCode + ")");
        if (const auto problem = analyzestore::store(file, outcome.result); problem.isNotEmpty())
            return finish(file, "failed", problem);
        finish(file, "ok", describe(outcome));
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
    const std::function<bool()>& cancelled;
    std::ostream& out;
    juce::String stage;
};

void printSummary(std::ostream& out, const FileTally& tally)
{
    out << tally.analysed << " analysed, " << tally.skipped << " skipped, " << tally.refused << " refused, " << tally.failed
        << " failed" << (tally.interrupted ? ", interrupted" : "") << "\n";
}

int exitFor(const FileTally& tally)
{
    return tally.refused == 0 && tally.failed == 0 && !tally.interrupted ? exitOk : exitFailure;
}
} // namespace

juce::String renderStemMix(const juce::File& a3mkv, const juce::File& out, const std::function<bool()>& cancelled)
{
    std::vector<std::unique_ptr<a3t::TrackDecoder>> decoders;
    for (int track = 1; track <= stemTracks; ++track)
    {
        auto decoder = a3t::TrackDecoder::open(a3mkv, track);
        if (decoder == nullptr || decoder->channels() < 1)
            return "stem " + juce::String(track) + " does not open";
        if (!decoders.empty() && decoder->sampleRate() != decoders.front()->sampleRate())
            return "the stems differ in sample rate";
        decoders.push_back(std::move(decoder));
    }

    out.deleteFile();
    juce::String problem;
    {
        std::unique_ptr<juce::OutputStream> stream(out.createOutputStream().release());
        if (stream == nullptr)
            return "cannot create " + out.getFullPathName();
        juce::FlacAudioFormat flac;
        const auto options = juce::AudioFormatWriterOptions{}
                                 .withSampleRate(decoders.front()->sampleRate())
                                 .withNumChannels(mixChannels)
                                 .withBitsPerSample(mixBits);
        auto writer = flac.createWriterFor(stream, options);
        if (writer == nullptr)
            return "cannot write FLAC to " + out.getFullPathName();
        problem = mixStems(decoders, *writer, cancelled);
    }
    if (problem.isNotEmpty())
        out.deleteFile();
    return problem;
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
            case Plan::skip: ++early.skipped; printLine(out, "skipped", file, why); break;
            case Plan::refuse: ++early.refused; printLine(out, "refused", file, why); break;
        }
    }
    if (toAnalyse.isEmpty())
    {
        printSummary(out, early);
        return exitFor(early);
    }

    juce::String problem;
    const auto endpoint = resolveSeparationEndpoint({}, environment, home, problem);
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
    if (const auto refused = checkCompatible(info, analyzeApiMinor))
    {
        err << "a3tunes analyze: " << refused->message << "\n";
        return exitFailure;
    }
    out << "separation server " << endpoint->toString() << ": image " << info.separatorVersion() << "; "
        << toAnalyse.size() << (toAnalyse.size() == 1 ? " file" : " files")
        << " to analyse (GPU time is billed by the server; Tunes has no estimate for the analyze job)\n"
        << std::flush;

    LibraryRun run(*client, cancelled, out);
    run.tally.skipped = early.skipped;
    run.tally.refused = early.refused;
    for (const auto& file : toAnalyse)
    {
        if (cancelled())
        {
            run.tally.interrupted = true;
            break;
        }
        run.analyse(file);
        if (run.tally.interrupted)
            break;
    }
    printSummary(out, run.tally);
    return exitFor(run.tally);
}

// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "AnalyzeKey.h"

#include "A3mkvInfo.h"
#include "A3mkvStemSet.h"
#include "InputAudio.h"
#include "StemReader.h"

#include <a3t/Reader.h>
#include <a3t/Writer.h>

namespace analyzekey
{
namespace
{
constexpr int blockFrames = 1 << 16;

juce::String textOf(const char* what)
{
    return juce::String::fromUTF8(what);
}

Mono failed(const juce::String& why)
{
    Mono mono;
    mono.failure = why;
    return mono;
}

// The first frame to read and how many: the middle window of a track longer than maxSeconds.
std::pair<juce::int64, juce::int64> windowOf(juce::int64 frames, double rate)
{
    const auto most = (juce::int64)(maxSeconds * rate);
    return frames <= most ? std::pair<juce::int64, juce::int64>{0, frames}
                          : std::pair<juce::int64, juce::int64>{(frames - most) / 2, most};
}

Keyed failure(const juce::String& why)
{
    Keyed keyed;
    keyed.ran = true;
    keyed.failure = why;
    return keyed;
}
} // namespace

Place libKeyFinderPlace()
{
    Place place;
    place.detector = keydetect::makeLibKeyFinderDetector();
    place.enabled = place.detector != nullptr;
    return place;
}

namespace
{
// The middle window of what `reader` holds, as one channel.
Mono readWindow(juce::AudioFormatReader* reader, const std::function<bool()>& cancelled)
{
    if (!reader || reader->numChannels < 1 || reader->sampleRate <= 0.0 || reader->lengthInSamples <= 0)
        return failed("the original does not read");

    Mono mono;
    mono.rate = reader->sampleRate;
    const auto channels = (int)reader->numChannels;
    const auto [first, count] = windowOf(reader->lengthInSamples, mono.rate);
    mono.samples.reserve((size_t)count);
    juce::AudioBuffer<float> block(channels, blockFrames);
    for (juce::int64 done = 0; done < count; done += blockFrames)
    {
        if (cancelled && cancelled())
            return failed("interrupted");
        const auto frames = (int)std::min<juce::int64>(blockFrames, count - done);
        if (!reader->read(&block, 0, frames, first + done, true, true))
            return failed("the original does not read");
        for (int i = 0; i < frames; ++i)
        {
            float sum = 0.0f;
            for (int c = 0; c < channels; ++c)
                sum += block.getSample(c, i);
            mono.samples.push_back(sum / (float)channels);
        }
    }
    return mono;
}
} // namespace

Mono readMono(const juce::File& a3mkv, const std::function<bool()>& cancelled)
{
    if (cancelled && cancelled())
        return failed("interrupted");
    const auto info = readA3mkvInfo(a3mkv);
    auto set = a3mkvStemSet(a3mkv, info);
    set.a3mkvOriginal = true; // slot 0 reads the original, track 0
    juce::AudioFormatManager formats;
    formats.registerBasicFormats();
    const std::unique_ptr<juce::AudioFormatReader> reader(createStemReader(set, 0, formats));
    return readWindow(reader.get(), cancelled);
}

Mono readInputMono(const juce::File& audio, const std::function<bool()>& cancelled)
{
    if (cancelled && cancelled())
        return failed("interrupted");
    juce::String problem;
    const auto reader = openInputAudio(audio, problem);
    if (reader == nullptr)
        return failed(problem.isNotEmpty() ? problem : juce::String("the original does not read"));
    return readWindow(reader.get(), cancelled);
}

Detection detect(keydetect::KeyDetector& detector, const Mono& mono)
{
    Detection detection;
    if (mono.failure.isNotEmpty())
    {
        detection.failure = mono.failure;
        return detection;
    }
    try
    {
        detection.key = keydetect::detectKey(detector, mono.samples, mono.rate);
    }
    catch (const std::exception& e)
    {
        detection.failure = textOf(e.what());
    }
    catch (...)
    {
        detection.failure = "the detector failed";
    }
    return detection;
}

juce::String Keyed::note() const
{
    return failure.isNotEmpty() ? "key not detected: " + failure : juce::String();
}

juce::String Keyed::line() const
{
    if (!ran)
        return {};
    if (failure.isNotEmpty())
        return note();
    return set ? "key: " + camelot + " (" + musical + ")" : juce::String("key: none found");
}

bool hasKey(const juce::File& a3mkv)
{
    const auto played = a3t::openTrackWithSidecar(a3mkv);
    if (played.status == a3t::Status::ok && played.data.analysis.key)
        return true;
    const auto own = a3t::openTrack(a3mkv);
    return own.status == a3t::Status::ok && own.data.analysis.key.has_value();
}

Keyed store(const juce::File& a3mkv, const Detection& detection)
{
    if (detection.failure.isNotEmpty())
        return failure(detection.failure);
    Keyed keyed;
    keyed.ran = true;
    if (!detection.key)
        return keyed;
    if (hasKey(a3mkv)) // typed, or found by another run, since the step began
    {
        keyed.ran = false;
        return keyed;
    }
    const auto opened = a3t::openTrack(a3mkv);
    if (opened.status != a3t::Status::ok)
        return failure("the file does not read");
    auto data = opened.data;
    data.analysis.key = a3t::Key{juce::String(detection.key->camelot), juce::String(detection.key->musical), 0.0, {}};
    data.revision = opened.data.revision + 1;
    if (const auto written = a3t::rewriteMetadata(a3mkv, data); !written.ok)
        return failure("cannot write: " + written.error);
    keyed.set = true;
    keyed.camelot = data.analysis.key->camelot;
    keyed.musical = data.analysis.key->musical;
    return keyed;
}

Background::Background(const Place& place, std::function<Mono()> read)
{
    if (!place.active())
        return;
    const auto detector = place.detector;
    pending = std::async(std::launch::async, [detector, read = std::move(read)] {
        try
        {
            return detect(*detector, read());
        }
        catch (const std::exception& e) // detect() never throws; a reader might
        {
            Detection failedRead;
            failedRead.failure = textOf(e.what());
            return failedRead;
        }
    });
}

Keyed Background::finish(const juce::File& a3mkv)
{
    return pending.valid() ? store(a3mkv, pending.get()) : Keyed{};
}

Keyed keySet(const juce::File& a3mkv, const Place& place, const std::function<bool()>& cancelled)
{
    if (!place.active() || (cancelled && cancelled()) || hasKey(a3mkv))
        return {};
    return store(a3mkv, detect(*place.detector, readMono(a3mkv, cancelled)));
}
} // namespace analyzekey

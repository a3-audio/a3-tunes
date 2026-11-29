// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "A3mkvWaveform.h"

#include "WaveformPeaks.h"

#include <juce_audio_basics/juce_audio_basics.h>

#include <a3t/Audio.h>

#include <cmath>

namespace
{
constexpr int pieceFrames = 64 * 1024;

using Outcome = ComputedWaveform::Outcome;

// One track decoded in pieces of pieceFrames, never more than one held: its peaks appended to `peaks`.
Outcome appendTrackPeaks(const juce::File& file, int track, int columns, int columnsPerSecond,
                         const std::function<bool()>& cancelled, std::vector<std::int8_t>& peaks, juce::String& problem)
{
    const auto decoder = a3t::TrackDecoder::open(file, track);
    if (decoder == nullptr || decoder->sampleRate() <= 0 || decoder->channels() <= 0)
    {
        problem = "audio track " + juce::String(track) + " cannot be decoded";
        return Outcome::unreadable;
    }
    const auto channels = decoder->channels();
    const auto capFrames = (juce::int64)maxWaveformSeconds * decoder->sampleRate();
    juce::AudioBuffer<float> piece(channels, pieceFrames);
    ColumnPeaks accumulator(decoder->sampleRate(), columnsPerSecond, columns, peaks);

    for (juce::int64 total = 0; total < capFrames;)
    {
        if (cancelled())
            return Outcome::interrupted;
        const auto want = (int)std::min<juce::int64>(pieceFrames, capFrames - total);
        const auto got = decoder->read(piece.getArrayOfWritePointers(), want);
        if (got <= 0)
            break;
        accumulator.add(piece.getArrayOfReadPointers(), channels, got);
        total += got;
    }
    if (decoder->failed())
    {
        problem = "audio track " + juce::String(track) + " failed while decoding";
        return Outcome::unreadable;
    }
    accumulator.finish();
    return Outcome::done;
}
} // namespace

ComputedWaveform computeA3mkvWaveform(const juce::File& file, const a3t::TrackLayout& layout, int columnsPerSecond,
                                      const std::function<bool()>& cancelled,
                                      const std::function<void(int track, int tracks)>& progress)
{
    ComputedWaveform result;
    if (layout.audioTracks < 1 || layout.sampleRate <= 0 || layout.lengthFrames <= 0 || columnsPerSecond <= 0)
    {
        result.problem = "no audio";
        return result;
    }
    if ((double)layout.lengthFrames / layout.sampleRate > maxWaveformSeconds)
    {
        result.problem = "longer than " + juce::String(maxWaveformSeconds / 3600) + " hours";
        return result;
    }

    // Columns come from track 0's exact length; the stems are written at the same length.
    const auto columns = (int)std::ceil((double)layout.lengthFrames / layout.sampleRate * columnsPerSecond);
    a3t::Waveform waveform;
    waveform.tracks = layout.audioTracks;
    waveform.columnsPerSecond = columnsPerSecond;
    waveform.peaks.reserve((size_t)waveform.tracks * (size_t)columns * 2);

    for (int track = 0; track < waveform.tracks; ++track)
    {
        if (progress)
            progress(track, waveform.tracks);
        result.outcome = appendTrackPeaks(file, track, columns, columnsPerSecond, cancelled, waveform.peaks, result.problem);
        if (result.outcome != Outcome::done)
            return result;
    }

    if (const auto misfit = a3t::checkWaveform(waveform, layout.audioTracks, layout.lengthFrames, layout.sampleRate);
        misfit.isNotEmpty())
    {
        result.outcome = Outcome::unreadable;
        result.problem = "computed waveform does not fit: " + misfit;
        return result;
    }
    result.waveform = std::move(waveform);
    return result;
}

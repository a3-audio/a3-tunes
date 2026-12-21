// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "WaveformPeaks.h"

#include "InputAudio.h"

#include <cmath>

namespace
{
std::int8_t toPeak(float sample)
{
    return (std::int8_t)juce::jlimit(-127, 127, juce::roundToInt(sample * 127.0f));
}

// Appends the min/max pairs of `columns` columns of one track; columns past its end stay 0.
void appendTrackPeaks(juce::AudioFormatReader& reader, int columns, int columnsPerSecond, std::vector<std::int8_t>& peaks)
{
    const auto channels = (int)reader.numChannels;
    ColumnPeaks accumulator(reader.sampleRate, columnsPerSecond, columns, peaks);
    juce::AudioBuffer<float> block(channels, 8192);
    for (juce::int64 position = 0; position < reader.lengthInSamples;)
    {
        const auto count = (int)std::min<juce::int64>(block.getNumSamples(), reader.lengthInSamples - position);
        reader.read(&block, 0, count, position, true, true);
        accumulator.add(block.getArrayOfReadPointers(), channels, count);
        position += count;
    }
    accumulator.finish();
}
} // namespace

std::optional<a3t::Waveform> computeWaveform(const std::array<juce::File, 5>& originalPlusStems,
                                             int columnsPerSecond, juce::String& problem)
{
    std::array<std::unique_ptr<juce::AudioFormatReader>, 5> readers;
    for (size_t t = 0; t < readers.size(); ++t)
        if ((readers[t] = openInputAudio(originalPlusStems[t], problem)) == nullptr)
            return std::nullopt;

    const auto& stem1 = *readers[1];
    const auto seconds = (double)stem1.lengthInSamples / stem1.sampleRate;

    a3t::Waveform waveform;
    waveform.tracks = (int)readers.size();
    waveform.columnsPerSecond = columnsPerSecond;
    const auto columns = (int)std::ceil(seconds * columnsPerSecond);
    waveform.peaks.reserve((size_t)(waveform.tracks * columns * 2));
    for (auto& reader : readers)
        appendTrackPeaks(*reader, columns, columnsPerSecond, waveform.peaks);
    return waveform;
}

std::optional<a3t::Waveform> computeOriginalWaveform(const juce::File& original, int columnsPerSecond,
                                                     juce::String& problem)
{
    const auto reader = openInputAudio(original, problem);
    if (reader == nullptr)
        return std::nullopt;
    a3t::Waveform waveform;
    waveform.tracks = 1;
    waveform.columnsPerSecond = columnsPerSecond;
    const auto columns = (int)std::ceil((double)reader->lengthInSamples / reader->sampleRate * columnsPerSecond);
    waveform.peaks.reserve((size_t)(columns * 2));
    appendTrackPeaks(*reader, columns, columnsPerSecond, waveform.peaks);
    return waveform;
}

ColumnPeaks::ColumnPeaks(double sampleRate, int columnsPerSecond, int columns, std::vector<std::int8_t>& peaks)
    : rate(sampleRate), perSecond(columnsPerSecond), totalColumns(columns), out(peaks)
{
}

juce::int64 ColumnPeaks::columnEnd() const
{
    return (juce::int64)std::ceil((column + 1) * rate / perSecond);
}

void ColumnPeaks::emitColumn()
{
    out.push_back(toPeak(low));
    out.push_back(toPeak(high));
    low = high = 0.0f;
    ++column;
}

void ColumnPeaks::add(const float* const* channelData, int numChannels, int numFrames)
{
    int done = 0;
    while (column < totalColumns && done < numFrames)
    {
        const auto end = columnEnd();
        if (position >= end)
        {
            emitColumn();
            continue;
        }
        const auto count = (int)std::min<juce::int64>(numFrames - done, end - position);
        for (int c = 0; c < numChannels; ++c)
        {
            const auto range = juce::FloatVectorOperations::findMinAndMax(channelData[c] + done, count);
            low = std::min(low, range.getStart());
            high = std::max(high, range.getEnd());
        }
        position += count;
        done += count;
        if (position >= end)
            emitColumn();
    }
}

void ColumnPeaks::finish()
{
    while (column < totalColumns)
        emitColumn();
}

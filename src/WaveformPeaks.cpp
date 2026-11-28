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
    const auto rate = reader.sampleRate;
    juce::AudioBuffer<float> block(channels, 8192);
    juce::int64 position = 0;

    for (int column = 0; column < columns; ++column)
    {
        const auto end = std::min(reader.lengthInSamples, (juce::int64)std::ceil((column + 1) * rate / columnsPerSecond));
        float low = 0.0f, high = 0.0f;
        while (position < end)
        {
            const auto count = (int)std::min<juce::int64>(block.getNumSamples(), end - position);
            reader.read(&block, 0, count, position, true, true);
            for (int c = 0; c < channels; ++c)
            {
                const auto range = juce::FloatVectorOperations::findMinAndMax(block.getReadPointer(c), count);
                low = std::min(low, range.getStart());
                high = std::max(high, range.getEnd());
            }
            position += count;
        }
        peaks.push_back(toPeak(low));
        peaks.push_back(toPeak(high));
    }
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

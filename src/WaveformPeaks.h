// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "a3t/Attachments.h"

#include <array>
#include <optional>
#include <vector>

// The format's suggestion (a3-mkv-format README): enough for StemDeck's normal zoom.
constexpr int defaultColumnsPerSecond = 150;

// The waveform.bin of a file whose track 0 is `originalPlusStems[0]` and stem n is [n]: min and
// max of all channels per column, as sample x 127. The column count is ceil(seconds x
// columnsPerSecond) of stem 1, the length every track is written at; a track read at another
// rate (the original before conversion) is laid on the same time axis. nullopt with `problem`
// naming the file when one cannot be read.
std::optional<a3t::Waveform> computeWaveform(const std::array<juce::File, 5>& originalPlusStems,
                                             int columnsPerSecond, juce::String& problem);

// The waveform.bin of a file that holds `original` alone (one track, its own length): the one upload's first
// file, before its stems are there.
std::optional<a3t::Waveform> computeOriginalWaveform(const juce::File& original, int columnsPerSecond,
                                                     juce::String& problem);

// Min/max of all channels per column, as sample x 127, fed frame by frame in pieces of any size, so a
// caller can hold one piece at a time. Column c ends at frame ceil((c + 1) x rate / columnsPerSecond);
// the pairs are appended to `peaks`. Frames past the last column are ignored; finish() completes
// the current column and pads the columns a shorter track never reached with 0.
class ColumnPeaks
{
public:
    ColumnPeaks(double sampleRate, int columnsPerSecond, int columns, std::vector<std::int8_t>& peaks);

    void add(const float* const* channelData, int numChannels, int numFrames);
    void finish();

private:
    juce::int64 columnEnd() const;
    void emitColumn();

    double rate;
    int perSecond;
    int totalColumns;
    std::vector<std::int8_t>& out;
    int column = 0;
    juce::int64 position = 0;
    float low = 0.0f, high = 0.0f;
};

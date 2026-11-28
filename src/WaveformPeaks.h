// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "a3t/Attachments.h"

#include <array>
#include <optional>

// The format's suggestion (a3-mkv-format README): enough for StemDeck's normal zoom.
constexpr int defaultColumnsPerSecond = 150;

// The waveform.bin of a file whose track 0 is `originalPlusStems[0]` and stem n is [n]: min and
// max of all channels per column, as sample x 127. The column count is ceil(seconds x
// columnsPerSecond) of stem 1, the length every track is written at; a track read at another
// rate (the original before conversion) is laid on the same time axis. nullopt with `problem`
// naming the file when one cannot be read.
std::optional<a3t::Waveform> computeWaveform(const std::array<juce::File, 5>& originalPlusStems,
                                             int columnsPerSecond, juce::String& problem);

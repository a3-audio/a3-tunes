// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
// The waveform of an existing .a3mkv computed from its own audio tracks, in memory: what
// `a3tunes add-waveform` stores, and what the GUI draws for a file that has none stored.
#pragma once

#include <a3t/Attachments.h>
#include <a3t/Reader.h>

#include <functional>
#include <optional>

// The longest audio decoded per track, as the library's decode cap (a3t::maxCountedSeconds).
constexpr int maxWaveformSeconds = 6 * 60 * 60;

struct ComputedWaveform
{
    enum class Outcome
    {
        done,        // `waveform` is set and fits the file (a3t::checkWaveform)
        interrupted, // `cancelled` said so
        unreadable   // `problem` says why
    } outcome = Outcome::unreadable;
    std::optional<a3t::Waveform> waveform;
    juce::String problem;
};

// Decodes every audio track of `file` (whose layout `layout` is, from a3t::openTrack) one piece at
// a time and returns their column peaks. `cancelled` is polled between pieces; `progress`, when
// set, is called before each track with (track, tracks).
ComputedWaveform computeA3mkvWaveform(const juce::File& file, const a3t::TrackLayout& layout, int columnsPerSecond,
                                      const std::function<bool()>& cancelled,
                                      const std::function<void(int track, int tracks)>& progress = {});

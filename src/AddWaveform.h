// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "Options.h"

#include <functional>
#include <iosfwd>

enum class WaveformOutcome
{
    added,       // waveform.bin computed, stored and verified
    wouldAdd,    // --dry-run: computed and checked, nothing written
    skipped,     // the file already has a valid waveform
    refused,     // not a file this command may touch; the file is unchanged
    failed,      // a refusal that happened while writing; the file is unchanged
    interrupted  // SIGINT/SIGTERM; the file is unchanged
};

struct WaveformFileResult
{
    WaveformOutcome outcome = WaveformOutcome::refused;
    juce::String detail;
};

// The longest audio this command decodes per track, as the library's decode cap (a3t::maxCountedSeconds).
constexpr int maxWaveformSeconds = 6 * 60 * 60;
constexpr int maxWaveformFiles = 20000;

// Computes the file's waveform.bin from its own audio tracks and stores it (a3t::addAttachments: the file
// is rewritten through a temporary and a rename, so it is whole before and after). `cancelled` is polled
// between pieces of audio; a cancelled file is never written.
WaveformFileResult addWaveformToFile(const juce::File& file, int columnsPerSecond, bool dryRun,
                                     const std::function<bool()>& cancelled);

// Every *.a3mkv under `directory`, sorted, without following symbolic links.
juce::Array<juce::File> findA3mkvFiles(const juce::File& directory);

// The command: one line a file and a summary. 0 when every file was added, skipped or would be added;
// 2 when any was refused, failed or interrupted, or the target is unusable.
int addWaveform(const AddWaveformOptions& options, const std::function<bool()>& cancelled, std::ostream& out,
                std::ostream& err);

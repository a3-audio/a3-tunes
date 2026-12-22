// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
// The local half of the one upload (Plan zero; the server's prepare job, api-v1.md 3.11), in two stages:
//   1. the grid is in: the set is written with the original alone, the server's grid on it, its analysis
//      stored and its hot cues set, so the track can be played and edited at once;
//   2. the job is done: its four stems go into that same file (a3t::addStems), with their section features and a
//      waveform of all five tracks, the final analysis (with its events) is stored, and the 3D events are made by
//      rules v5.
// Stage 2 keeps whatever the DJ changed in between: it never writes the grid, the cues or the tags, and every
// write reads the file as it is then. Its writes hold the file's lock (in the cache, a3t::lockPathFor, as addStems takes it).
#pragma once

#include "AnalyzeResult.h"
#include "Separator.h" // StemSourceInfo

#include <a3t/Model.h>
#include <a3t/Writer.h>

#include <array>
#include <functional>
#include <optional>

namespace oneupload
{
// How stage 2 puts the stems into the set; a3t::addStems unless a test says otherwise.
using StemAdder = std::function<a3t::AddStemsResult(const juce::File& a3mkv, const a3t::AddStemsRequest&)>;
StemAdder realStemAdder();

// The set's a3t.json analysis from the server's grid: its own grid (analyze::setGridFrom), the analysis stored
// under analyzestore's key, the suggested hot cues (analyzecues::suggest, firstSound from `waveform`). `data`
// keeps everything else it holds (the track's fields from the original's tags).
void putGrid(a3t::A3tData& data, const analyze::Result& grid, const a3t::Waveform& originalWaveform,
             double lengthSeconds);

// Stage 1: `output` written from `original` alone, with `data` (the track's fields) and the grid put on it.
// Empty, or why not (nothing is left at `output` then).
juce::String writeOriginalOnlySet(const juce::File& original, const juce::File& output, a3t::A3tData data,
                                  const analyze::Result& grid);

// The file holds the original and no stem: the set of a stage 1 whose stems are still missing.
bool holdsOriginalOnly(const juce::File& a3mkv);

struct StageTwo
{
    bool stemsAdded = false; // the four stems are in the file
    bool finished = false;   // and the rest too: waveform, sections, final analysis, 3D events
    juce::String problem;    // !finished: why not, in plain words
    juce::String eventsLine; // the events command's line for the set, once rules v5 ran
};

struct StemsToAdd
{
    std::array<juce::File, 4> stems;
    std::array<juce::String, 4> labels;
    StemSourceInfo source;
    analyze::Result analysis; // the final document (complete, with events)
};

// Stage 2 on `a3mkv`. onStage hears "stems" (adding them) and "events".
StageTwo addStemsAndFinish(const juce::File& a3mkv, const StemsToAdd&, const StemAdder&,
                           const std::function<bool()>& cancelled,
                           const std::function<void(const juce::String& stage)>& onStage);
} // namespace oneupload

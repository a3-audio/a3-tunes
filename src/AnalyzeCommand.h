// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
// `a3tunes analyze <file|folder> [--force]`: the separation server's analyze job for sets that are
// already separated. Each .a3mkv's four stems are mixed into one FLAC (the mixed track the job
// takes), sent to the server set with `a3tunes server set` and its token, and the answer is stored
// in the file (AnalyzeStore.h). Nothing is separated again; the audio of the file is never rewritten.
#pragma once

#include "Options.h"
#include "SeparationServer.h"

#include <functional>
#include <iosfwd>

// Mixes stems 1..4 of `a3mkv` into a 16-bit stereo FLAC at the stems' rate. Empty on success, else
// why not (an interrupted mix also says so); `out` is then removed.
juce::String renderStemMix(const juce::File& a3mkv, const juce::File& out, const std::function<bool()>& cancelled);

// One line a file and a summary. Files that already hold a schema-1 analysis are skipped unless
// options.force; when nothing is left to analyse, the server is never asked. 0 when every file was
// analysed or skipped; 2 otherwise, or when the server cannot be used.
int analyzeLibrary(const AnalyzeOptions& options, const juce::StringPairArray& environment, const juce::File& home,
                   const SeparationClientFactory& makeClient, const std::function<bool()>& cancelled, std::ostream& out,
                   std::ostream& err);

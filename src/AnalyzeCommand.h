// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
// `a3tunes analyze <file|folder> [--force]`: the separation server's analyze job for sets that are
// already separated. Each .a3mkv's four stems go up as one 8-channel FLAC, a stereo pair per stem in
// bus order, named by `stems` (api-v1.md 3.10); a file of the original alone goes up as its stereo
// original, without stem names. The server is the one set with `a3tunes server set` and its token;
// the answer is stored in the file (AnalyzeStore.h). Nothing is separated again; the audio of the
// file is never rewritten.
#pragma once

#include "Options.h"
#include "SeparationServer.h"

#include <array>
#include <functional>
#include <iosfwd>
#include <vector>

// Writes audio tracks `tracks` of `a3mkv` (0 the original, n stem n) into a 16-bit FLAC at their rate,
// one stereo pair per track in the given order (a mono track fills both channels of its pair). Empty
// on success, else why not ("interrupted" after a stop); `out` is then removed.
juce::String renderAnalyzeUpload(const juce::File& a3mkv, const std::vector<int>& tracks, const juce::File& out,
                                 const std::function<bool()>& cancelled);

// The names the analyze job's `stems` field gives a set's stems 1..4 (its channel pairs 1..4): the
// labels, trimmed and lower case, when they are the server's names and cover its four roles (bass:
// low|bass, drums: tops|drums, music: music|other, vocals); else `modelSetStems` (the server's names of
// the set that separated the file, in bus order) when they do; else the stem creator's bus order
// drums, bass, other, vocals.
juce::StringArray analyzeStemNames(const std::array<juce::String, 4>& labels, const juce::StringArray& modelSetStems);

// One line a file and a summary. Files that already hold a schema-1 analysis are skipped unless
// options.force (four stems under only a prepare job's grid, "complete": false, are analysed); when nothing is left
// to analyse, the server is never asked. With options.checkEvents every analysed or skipped file then gets
// analyzefinish::checkEvents, its status on a line of its own ("  x.a3mkv: events added", "  x.a3mkv: skipped,
// events present", "  x.a3mkv: skipped, no stems, no 3D events"), and a "3D events: ..." line follows the summary.
// 0 when every file was analysed or skipped and no missing event failed to be made; 2 otherwise, or when the server
// cannot be used.
int analyzeLibrary(const AnalyzeOptions& options, const juce::StringPairArray& environment, const juce::File& home,
                   const SeparationClientFactory& makeClient, const std::function<bool()>& cancelled, std::ostream& out,
                   std::ostream& err);

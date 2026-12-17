// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
// Where an .a3mkv keeps its analyze result: a3t.json's analysis section, key "analyze" (an unknown
// analysis key to the format, which every reader and writer carries over). Written in place through
// a3t::rewriteMetadata, so the audio is never read or rewritten; the revision stays as it is, as
// add-waveform and add-sections leave it, so the rig's sidecar still compares as before.
#pragma once

#include "AnalyzeResult.h"

#include <a3t/Model.h>

#include <optional>

namespace analyzestore
{
inline constexpr const char* key = "analyze";

// The stored result, when it reads as schema 1; nullopt when absent, of another schema or broken.
std::optional<analyze::Result> read(const a3t::A3tData&);

// Stores `result` under the key, every other key and the file's audio untouched, and reads it back.
// Empty on success, else why the file is unchanged (or, after a write, what the read-back said).
juce::String store(const juce::File& a3mkv, const analyze::Result& result);
} // namespace analyzestore

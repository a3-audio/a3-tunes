// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
// `a3tunes fold`'s second part: the levels file an earlier run left beside an .a3mkv (<name>.a3analysis.json) goes into
// the file as its levels.json attachment (LevelsInFile.h), is read back, and only then is the file beside it moved out
// of the library, to <cacheDir>/folded/<key>-<name>.a3analysis.json.folded-<date>-<time>. Nothing is deleted.
#pragma once

#include "LevelsInFile.h"

namespace foldlevels
{
enum class Kind
{
    folded,    // the file holds the levels; the file beside it is set aside
    wouldFold, // a dry run: it would be folded
    nothing,   // no levels file beside the set
    mismatch,  // a levels file of another state of the set (another key, or damaged): reported and left as it is
    failed     // left as it was (or, said so, not even that): unreadable, locked, a write or read-back that failed, or a
               // rename that failed
};

struct Result
{
    Kind kind = Kind::failed;
    juce::String text;
    juce::File setAside; // folded: where the levels file went
};

// The levels file beside `a3mkv`, when it was written for the file as it is now: its key is the one it was written
// under (name, size and time of the file, AnalysisCache::keyFor), so it holds the levels of the file's audio. A file
// that already holds its own levels keeps them; the levels file is set aside all the same. `dryRun`: the checks
// alone, nothing written, no lock taken.
Result foldLevels(const juce::File& a3mkv, bool dryRun = false, const levelsinfile::Steps& = {});

// The word the command prints for a result ("folded", "would fold", "mismatch", "failed").
const char* wordFor(Kind);
} // namespace foldlevels

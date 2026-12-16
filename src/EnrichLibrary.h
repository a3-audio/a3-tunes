// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "Enrichment.h"
#include "Options.h"

#include <functional>
#include <iosfwd>

enum class EnrichOutcome
{
    filled,     // fields written
    wouldFill,  // not applied: said what would be written
    skipped,    // nothing to fill (the track has a genre) or nothing to look up with
    nothing,    // Discogs answered, no release of this artist
    refused,    // not a file this command may touch
    failed      // Discogs or the write failed; the file is unchanged
};

struct EnrichFileResult
{
    EnrichOutcome outcome = EnrichOutcome::refused;
    juce::String detail;
};

// Looks one track up on Discogs (a release of the same artist, score >= minScore) and fills what the track leaves empty:
// genre (genres, then styles), label and year. Never replaces a value. Only a track without a genre is looked up.
EnrichFileResult enrichFile(const juce::File&, const std::string& token, HttpTransport&, const enrichment::Waiter&,
                            bool apply, double minScore);

// Every .a3mkv under the target, one line each and a summary; waits between requests. 0 when nothing was refused or failed.
int enrichLibrary(const EnrichOptions&, const std::string& token, HttpTransport&, const enrichment::Waiter&,
                  const std::function<bool()>& cancelled, std::ostream& out, std::ostream& err);

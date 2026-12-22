// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
// The stems' levels of an .a3mkv go into the file, as its levels.json attachment (a3-analysis' StemLevelsFile.h), and
// never into a file beside it: a copied set carries them. The write takes the route every write into a set takes
// here: the set's lock (never waits), a check that the file is still the one measured, a way back (a hard link, or a
// copy), a whole rewrite, a read-back; on any failure the file is put back. Its a3t.json is not changed, revision
// included, so a rig's sidecar still compares as before.
#pragma once

#include "SetWrite.h"

#include <StemLevelsFile.h>

#include <a3t/Writer.h>

#include <functional>
#include <optional>
#include <string>

namespace levelsinfile
{
// The steps that touch the file, replaceable so a test can make each one fail.
struct Steps
{
    // Always a new file: the way back is a second name of the old one, which an in-place save would change too.
    std::function<a3t::WriteResult(const juce::File&, const a3t::A3tData&, const a3t::AnalysisAttachments&)> rewrite =
        [](const juce::File& file, const a3t::A3tData& data, const a3t::AnalysisAttachments& attachments) {
            return a3t::rewriteMetadataWholeWith(file, data, attachments);
        };
    std::function<std::optional<juce::String>(const juce::File&)> readBack = a3t::readLevels;
};

// Why the file is no longer the one the levels were measured from (asked under the lock); empty when it is.
using StillTheSame = std::function<juce::String()>;

// `document` into `a3mkv`. Empty once the file holds it, else why not (and the file is as it was).
juce::String store(const juce::File& a3mkv, const std::string& document, const StillTheSame&, const Steps& = {});

// The levels a preparation of an .a3mkv measures, held until its events are written and then stored in the file: give
// writer() to prepareevents::Options::storeA3mkvLevels, prepare, then store(). The events' own write (into the sidecar
// or the file) checks that the file is as it read it, so the levels come after it, never in between. The file must
// still hold the audio the levels were measured from (stemlevels::keyFor before and at the write).
class Deferred
{
public:
    explicit Deferred(const StemSet&);

    stemlevels::A3mkvWriter writer();
    bool holdsLevels() const { return document.has_value(); }

    // Empty when there was nothing to store or the file holds them now; else why not (the file is as it was).
    juce::String store(const Steps& = {});

    // The measured document for the events' own rewrite of the file (fold::writeInto's `levels`), when the file still
    // holds the audio measured; nullopt when there is none or it does not. Once that write holds, storedWithTheWrite():
    // store() then has nothing left to do, and the set gets one rewrite, not two.
    std::optional<juce::String> forTheEventsWrite() const;
    void storedWithTheWrite() { document.reset(); }

private:
    // Why the file no longer holds the audio the levels were measured from; empty when it does.
    juce::String whyOtherAudio() const;

    StemSet set;
    juce::String keyBefore;
    std::optional<std::string> document;
};
} // namespace levelsinfile

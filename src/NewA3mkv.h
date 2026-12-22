// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
// NEW a3mkv (the STEM page's key): a new .a3mkv from four finished stem files and, optionally, the mix as its
// original, without any UI. What the stems are is the user's business: each stem's label is what they typed (by
// default the stem file's own name), never a name this code picks. Every file is checked first (WAV, AIFF or FLAC as
// prepare reads them, 44.1 kHz, all exactly as long: the writer pads and cuts nothing), then the set is written by
// a3t::writeTrack, the writer `a3t build` uses, as FLAC 44.1 kHz / 24 bit, to a hidden temporary name in the target
// folder, and only then given its name, never over a file that is there. Nothing but the new .a3mkv is left in the
// folder: not on a refusal, a failure or a cancel either.
#pragma once

#include <a3t/Model.h>

#include <juce_core/juce_core.h>

#include <array>
#include <functional>

namespace newa3mkv
{
// The rate every source must have: the rig plays 44.1 kHz, and a file at another rate is refused, not resampled.
constexpr int sampleRate = 44100;

struct Request
{
    std::array<juce::File, a3t::numStems> stems;   // Stem 1..4: all four required
    std::array<juce::String, a3t::numStems> labels; // the user's names for them; empty: no label
    juce::File original;                            // the mix, optional; none: the writer's silent original
    a3t::A3tData data;                              // the track's fields as typed (its stems' labels are `labels`)
    juce::File folder;                              // the library folder the set goes into
};

struct Result
{
    bool ok = false;
    bool cancelled = false;
    juce::File file;     // ok: the new set
    juce::String message; // ok: what was made; else why not, naming the file
};

// The four stems are chosen: what CREATE needs before it can be pressed.
bool hasAllStems(const Request&);

// A stem row's label until the user types one: the stem file's own name without its extension.
juce::String defaultLabel(const juce::File& stem);

// The title until the user types one: the original's file name without extension, else the first stem's.
juce::String defaultTitle(const juce::File& original, const juce::File& firstStem);

// The track fields a mix's own tags give (InputTags.h, as prepare reads them), the title its file name where no tag
// names one: what the dialog fills into the fields still empty. The set itself keeps the mix's tags as its
// track.tags (the STEM page's ORIGINAL TAGS).
a3t::TrackInfo fieldsOfMix(const juce::File& original);

// "<Artist> - <Title>.a3mkv" ("<Title>.a3mkv" without an artist), legal on the file systems a library lives on
// (a USB stick's too): path separators and the characters FAT refuses become '_', control characters go, no leading
// dot (a hidden file) and no trailing dot or space, at most 200 bytes. Empty without a title.
juce::String fileNameFor(const juce::String& artist, const juce::String& title);

// Where the set would go: <folder>/<fileNameFor(artist, title)>; none without a title.
juce::File targetOf(const Request&);

// Checks every source, then writes the set. `progress` hears a line a step (on the calling thread); `cancelled` is
// asked between steps: once true, nothing more is done and whatever was written goes.
Result create(const Request&, const std::function<void(const juce::String&)>& progress,
              const std::function<bool()>& cancelled);
} // namespace newa3mkv

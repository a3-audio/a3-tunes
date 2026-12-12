// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "a3t/Model.h"

#include <string>
#include <utility>
#include <vector>

// Tags as the file carries them: name and raw bytes, in file order.
using InputTags = std::vector<std::pair<std::string, std::string>>;

// The tags of the input's container (Vorbis comments of a FLAC, INFO/ID3 chunks of WAV and AIFF),
// through the libav that the a3mkv reader and writer link anyway. Empty when there are none or
// they cannot be read; never an error. At most 256 entries (the rest is ignored, not counted), names
// cut at 257 bytes (so an over-long one stays refusable) and values at 4096; container artefacts
// (major_brand, minor_version, compatible_brands, encoder) dropped. Order, duplicates and case are what
// libav hands over: it joins a repeated name case-insensitively with ';' and moves that entry to the end,
// which is the case for Vorbis comments (FLAC, Ogg).
InputTags readInputTags(const juce::File& file);

// Carries the common tags into the track block: title, artist, album, albumArtist, genre, label,
// composer, lyricist, remixer, comment, isrc, year, trackNo, discNo and rating (1..5; 0 is "not
// rated"). Names are matched without regard to case; the first non-empty value wins (year, track,
// disc, rating: the first that parses). Every value is valid UTF-8 without control, invisible or
// bidi characters (a NUL ends it), trimmed and at most 512 bytes, else it counts as absent; fields
// without a usable tag stay as they are. ReplayGain, copyright, URL and UPC have no field: they
// live in track.tags (sourceTagsOf).
void applyInputTags(const InputTags& tags, a3t::TrackInfo& track);

// Every tag for the container's track.tags, verbatim and in the order given (duplicates and case kept),
// cleaned only as far as the format demands: in a value, control, invisible and bidi characters
// become one space (a run is one space, then trimmed), a NUL ends it, and it is cut at 4096 bytes;
// an empty value stays. An entry the format would refuse (empty or over-long name, a name with
// '=' or a control character, invalid UTF-8) is dropped and counted, as is any entry of the list past the 256th.
struct SourceTags
{
    std::vector<a3t::SourceTag> tags;
    int skipped = 0;
};
SourceTags sourceTagsOf(const InputTags& tags);

// Opening a file whose fields are empty while track.tags holds the original's tags (a converted file): each
// field that is still empty (a string with no text, a number at 0) takes what applyInputTags makes of those
// tags. A field with a value keeps it, and track.tags is not touched. In memory only: nothing is written.
void fillEmptyFromSourceTags(a3t::TrackInfo& track);

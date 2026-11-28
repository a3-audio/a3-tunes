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
// they cannot be read; never an error. At most 256 entries of 4096 bytes each, in file order with
// duplicates kept; container artefacts (major_brand, minor_version, compatible_brands, encoder) dropped.
InputTags readInputTags(const juce::File& file);

// Carries the tags into the track block: title, artist, album, albumArtist, genre, label,
// composer, lyricist, remixer, comment, isrc, year, trackNo, discNo and rating (0..5). Names are
// matched without regard to case, the first non-empty value wins (year, track, disc, rating: the first that parses). Not carried: ReplayGain,
// copyright, URL, UPC. Every value is valid UTF-8 without control, invisible or bidi characters (a NUL ends it), trimmed and at most
// 512 bytes, else it counts as absent; fields without a usable tag stay as they are.
void applyInputTags(const InputTags& tags, a3t::TrackInfo& track);

// Every tag for the container's track.tags, verbatim and in file order (duplicates and case kept),
// cleaned only as far as the format demands: in a value, control, invisible and bidi characters
// become one space (a run is one space, then trimmed), a NUL ends it, and it is cut at 4096 bytes;
// an empty value stays. An entry the format would refuse (empty or over-long name, a name with
// '=' or a control character, invalid UTF-8) is dropped and counted, as is any entry past the 256th.
struct SourceTags
{
    std::vector<a3t::SourceTag> tags;
    int skipped = 0;
};
SourceTags sourceTagsOf(const InputTags& tags);

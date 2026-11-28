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
// they cannot be read; never an error.
InputTags readInputTags(const juce::File& file);

// Carries the tags into the track block: title, artist, album, albumArtist, genre, label,
// composer, lyricist, remixer, comment, isrc, year, trackNo, discNo and rating (0..5). Names are
// matched without regard to case, the first non-empty value wins. Not carried: ReplayGain,
// copyright, URL, UPC. Every value is valid UTF-8 without control characters, trimmed and at most
// 512 bytes, else it counts as absent; fields without a usable tag stay as they are.
void applyInputTags(const InputTags& tags, a3t::TrackInfo& track);

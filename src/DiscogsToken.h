// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "CurlHttpTransport.h"

#include <juce_core/juce_core.h>

#include <optional>
#include <string>

// The Discogs personal access token for the metadata lookup. Read order: DISCOGS_TOKEN in `environment`, then
// <home>/.config/a3-tunes/discogs.token (refused unless only the owner can read it). On failure returns nullopt and
// sets `problem`, which names the variable and the file but never a value.
namespace discogs
{
std::optional<std::string> readToken(const juce::StringPairArray& environment, const juce::File& home, juce::String& problem);

juce::File tokenFile(const juce::File& home);

// Writes the token (cleaned of quotes and spaces around it) to tokenFile(home) with mode 0600 in a folder with mode
// 0700, through a temporary renamed over the old file, the way the separation token is saved: readToken, and so
// `a3tunes enrich`, finds it there. Refuses an empty value or one with spaces; `problem` never quotes the value.
bool saveToken(const juce::File& home, const juce::String& value, juce::String& problem);

// Removes tokenFile(home). True when no file is left (also when there was none).
bool removeToken(const juce::File& home, juce::String& problem);

// How a request to Discogs waits: one lookup or one token check the user is waiting for.
CurlTransportSettings transportSettings();
} // namespace discogs

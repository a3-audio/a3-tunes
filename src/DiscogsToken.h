// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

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
} // namespace discogs

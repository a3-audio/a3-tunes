// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
// The bearer token of the separation server (Plan 13.6 D, "Settings and token"). It reaches the
// server only in the Authorization header; no message, log or string representation carries it.
#pragma once

#include <juce_core/juce_core.h>

#include <optional>

struct SeparationToken
{
    juce::String value;

    // A printable description that never names the value.
    juce::String toString() const;
};

// The environment variable that overrides the stored token (the server reads its own from the
// variable of the same name, so one machine running both needs it set once).
extern const char* const separationTokenEnvironmentKey;

// The contract's token alphabet (api-v1.md section 2): 1 to 256 visible ASCII characters.
bool isValidSeparationToken(const juce::String& value);

juce::File separationTokenFile(const juce::File& home);

// The environment first, then <home>/.config/a3-tunes/separation.token (refused unless it is a
// regular file only its owner can read). An empty or relative home reads no file. On failure
// returns nullopt and sets `problem`, which names files but never their content.
std::optional<SeparationToken> readSeparationToken(const juce::StringPairArray& environment,
                                                   const juce::File& home, juce::String& problem);

// Writes the token file with mode 0600 in a folder with mode 0700, through a temporary renamed
// over the old file. Refuses a value outside the contract's alphabet without quoting it.
bool saveSeparationToken(const juce::File& home, const SeparationToken& token, juce::String& problem);

enum class SeparationTokenSource
{
    environment,
    tokenFile,
    missing
};

// Where readSeparationToken finds the token, for the Settings window: the source, never the value.
SeparationTokenSource separationTokenSource(const juce::StringPairArray& environment, const juce::File& home,
                                            juce::String& problem);
// "found via env (A3SEP_TOKEN)", "found via token file (~/.config/a3-tunes/separation.token)", "missing: <problem>".
juce::String describeSeparationTokenSource(SeparationTokenSource source, const juce::String& problem);

// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <juce_core/juce_core.h>

#include <cstdio>

// `a3tunes token set`: prompts on `out`, reads the separation server's token from `in` (echo off
// when `in` is a terminal) and saves it (SeparationToken). The value is never written to `out`.
int runTokenSet(std::FILE* in, std::FILE* out, const juce::File& home);

// `a3tunes token check`: where the separation token is found, never its value.
int runTokenCheck(const juce::StringPairArray& environment, const juce::File& home, std::FILE* out);

// `a3tunes token set --modal` / `token check --modal`: the Modal token id and secret, for
// `a3tunes setup` and `prepare --separator-tool` (13.6i removes them).
int runModalTokenSet(std::FILE* in, std::FILE* out, const juce::File& home);
int runModalTokenCheck(const juce::StringPairArray& environment, const juce::File& home, std::FILE* out);

// The process environment as key/value pairs.
juce::StringPairArray processEnvironment();

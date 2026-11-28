// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <juce_core/juce_core.h>

#include <cstdio>

// `a3tunes token set`: prompts on `out`, reads id and secret from `in` (echo off when `in`
// is a terminal) and saves them. Neither value is ever written to `out`.
int runTokenSet(std::FILE* in, std::FILE* out, const juce::File& home);

// `a3tunes token check`: reports only whether a token is present, never its value.
int runTokenCheck(const juce::StringPairArray& environment, const juce::File& home, std::FILE* out);

// The process environment as key/value pairs.
juce::StringPairArray processEnvironment();

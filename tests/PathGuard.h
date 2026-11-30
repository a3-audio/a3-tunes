// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <juce_core/juce_core.h>

#include <cstdlib>

// Sets PATH for a scope and puts the old value back.
struct PathGuard
{
    juce::String saved = juce::SystemStats::getEnvironmentVariable("PATH", {});
    explicit PathGuard(const juce::String& value) { setenv("PATH", value.toRawUTF8(), 1); }
    ~PathGuard() { setenv("PATH", saved.toRawUTF8(), 1); }
    PathGuard(const PathGuard&) = delete;
    PathGuard& operator=(const PathGuard&) = delete;
};

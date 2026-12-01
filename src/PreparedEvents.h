// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "TempoAnalysis.h"
#include "a3t/Events.h"

#include <array>
#include <functional>
#include <vector>

struct EventsJob
{
    std::array<juce::File, 4> stems;
    std::array<juce::String, 4> labels;
    BeatGrid grid;
};

struct EventsProgress
{
    std::function<bool()> shouldAbort;                     // asked between the steps and while measuring
    std::function<void(const juce::String& stage)> onStage; // levels, bars, rules
};

struct EventsResult
{
    bool ok = false;
    juce::String error;
    std::vector<a3t::Event> events; // as the rules made them (origin prepared), in the format's order
};

// StemDeck's event rules (v3) on the stems, in-process (a3-analysis' PrepareEvents): no Python, no
// ffmpeg, nothing written. Rules that find nothing give no events; stems that cannot be measured, no
// grid or an abort are a failure.
EventsResult prepareEvents(const EventsJob& job, const EventsProgress& progress = {});

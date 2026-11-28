// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "TempoAnalysis.h"
#include "ToolRunner.h"
#include "a3t/Events.h"

#include <array>
#include <vector>

struct EventsJob
{
    std::array<juce::File, 4> stems;
    std::array<juce::String, 4> labels;
    BeatGrid grid;
    juce::File workDir; // the tool's library and cache are made in here
    juce::File tool;    // stemdeck-prepare-events
    juce::File ffmpeg;  // the decoder the rules use
};

struct EventsResult
{
    bool ok = false;
    juce::String error;
    std::vector<a3t::Event> events; // as the rules wrote them (origin prepared)
};

// StemDeck's Python event rules on the stems. The tool works on a library of sets and takes the
// grid from StemDeck's analysis cache, so it gets the smallest such library: the four stems
// linked in as one set (`track - N - <label>.flac`) and a cache holding only their grid. No
// events file afterwards is no events (the rules found nothing); a set the tool skipped, or a
// failing tool, is a failure.
EventsResult prepareEvents(const EventsJob& job, ToolRunner& runner);

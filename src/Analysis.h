// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "TempoAnalysis.h"
#include "a3t/Attachments.h"

#include <array>

struct AnalysisResult
{
    bool ok = false;
    juce::String error;
    BeatGrid grid;                 // valid when ok
    a3t::SectionFeatures sections; // one frame a beat from the grid's first beat
};

// Tempo, downbeat and section features of the four stems, in process (a3-analysis, as StemDeck
// computes them on load). Fails, with a message, when no beat grid is found (nothing rhythmic)
// or a stem cannot be read.
// `shouldAbort` is polled by the analysis; an aborted run is a failure.
AnalysisResult runAnalysis(const std::array<juce::File, 4>& stems, const std::array<juce::String, 4>& labels,
                           const std::function<bool()>& shouldAbort = [] { return false; });

a3t::SectionFeatures toSectionFeatures(const sections::Features& features);

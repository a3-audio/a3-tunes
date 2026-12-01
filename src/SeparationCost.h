// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
// The cost line of a separation on a service (Plan 13.6 C, "Cost model"): GPU seconds from the
// server's hint or this endpoint's own measurement, a price only where the user set one. Replaces
// Separator.h's Modal-and-A10 constants once prepare uses the service (13.6f).
#pragma once

#include "SeparationService.h"

#include <optional>

// The server's cost hint until a server is asked: a3-stem-separator's cost.GPU_SECONDS_PER_AUDIO_SECOND,
// the figure /v1/info reports with measured=false.
constexpr double unmeasuredGpuSecondsPerAudioSecondPerRun = 0.3;

struct CostModel
{
    enum class Mode
    {
        none,        // an own server, a fixed monthly price: GPU time only, no money
        perGpuSecond // billed per GPU second at usdPerGpuSecond
    };

    Mode mode = Mode::none;
    double usdPerGpuSecond = 0;
    // GPU seconds per audio second per checkpoint run measured on this endpoint; replaces the
    // server's hint when set.
    std::optional<double> measuredFactor;

    // Modal's A10 rate, modal.com/pricing as read on 2026-10-28 (cost.py's figure).
    static CostModel modalA10();
};

struct ServiceCostEstimate
{
    double audioSeconds = 0;
    juce::String modelSet;
    int checkpointRuns = 0;
    double factor = 0; // GPU seconds per audio second per run
    bool factorMeasured = false;
    double gpuSeconds = 0;
    std::optional<double> usd; // only with a price
};

// nullopt for a negative length or a set without checkpoint runs.
std::optional<ServiceCostEstimate> estimateServiceCost(double audioSeconds, const ModelSetInfo& set,
                                                       const CostHint& hint, const CostModel& model);

// "4.0 min of audio, set space4, about 216 GPU s, about $0.07, estimate"; without a price "..., no
// price set, estimate"; a factor neither side measured adds "(factor not measured)" after the GPU s.
juce::String describeCost(const ServiceCostEstimate& cost);

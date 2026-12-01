// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "SeparationCost.h"

CostModel CostModel::modalA10()
{
    CostModel model;
    model.mode = Mode::perGpuSecond;
    model.usdPerGpuSecond = 0.000306; // modal.com/pricing, 2026-10-28, as cost.py
    return model;
}

std::optional<ServiceCostEstimate> estimateServiceCost(double audioSeconds, const ModelSetInfo& set,
                                                       const CostHint& hint, const CostModel& model)
{
    const double factor = model.measuredFactor ? *model.measuredFactor : hint.gpuSecondsPerAudioSecondPerRun;
    if (audioSeconds < 0 || set.checkpointRuns <= 0 || factor <= 0)
        return std::nullopt;

    ServiceCostEstimate cost;
    cost.audioSeconds = audioSeconds;
    cost.modelSet = set.name;
    cost.checkpointRuns = set.checkpointRuns;
    cost.factor = factor;
    cost.factorMeasured = model.measuredFactor.has_value() || hint.measured;
    cost.gpuSeconds = audioSeconds * factor * set.checkpointRuns;
    if (model.mode == CostModel::Mode::perGpuSecond)
        cost.usd = cost.gpuSeconds * model.usdPerGpuSecond;
    return cost;
}

juce::String describeCost(const ServiceCostEstimate& cost)
{
    auto text = juce::String(cost.audioSeconds / 60.0, 1) + " min of audio, set " + cost.modelSet + ", about "
                + juce::String(juce::roundToInt(cost.gpuSeconds)) + " GPU s";
    if (!cost.factorMeasured)
        text << " (factor not measured)";
    text << (cost.usd ? ", about $" + juce::String(*cost.usd, 2) : juce::String(", no price set"));
    return text + ", estimate";
}

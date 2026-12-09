// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "TempoModel.h"

#include <algorithm>
#include <cmath>

namespace tempo
{
int percent(Range range)
{
    switch (range)
    {
    case Range::narrow: return 8;
    case Range::middle: return 16;
    case Range::wide: return 50;
    }
    return 8;
}

Range next(Range range)
{
    switch (range)
    {
    case Range::narrow: return Range::middle;
    case Range::middle: return Range::wide;
    case Range::wide: return Range::narrow;
    }
    return defaultRange;
}

std::optional<Range> rangeOf(int value)
{
    for (const auto range : {Range::narrow, Range::middle, Range::wide})
        if (percent(range) == value)
            return range;
    return std::nullopt;
}

juce::String rangeWord(Range range)
{
    return juce::String::fromUTF8("\xc2\xb1") + juce::String(percent(range)) + "%";
}

juce::String bpmText(std::optional<double> gridBpm, double ratio)
{
    if (!gridBpm || *gridBpm <= 0.0)
        return "--";
    return juce::String(*gridBpm * ratio, 1);
}

juce::String percentText(double ratio)
{
    const auto tenths = std::round((ratio - 1.0) * 1000.0);
    if (tenths == 0.0)
        return "0.0%";
    return (tenths > 0.0 ? "+" : "") + juce::String(tenths / 10.0, 1) + "%";
}
} // namespace tempo

void TempoModel::setRange(tempo::Range range)
{
    chosen = range;
}

void TempoModel::setRatio(double ratio)
{
    tempoRatio = ratio;
}

double TempoModel::position() const
{
    const auto span = tempo::percent(chosen) / 100.0;
    return std::clamp((tempoRatio - 1.0) / span, -1.0, 1.0);
}

void TempoModel::setPosition(double position)
{
    tempoRatio = 1.0 + std::clamp(position, -1.0, 1.0) * tempo::percent(chosen) / 100.0;
}

void TempoModel::reset()
{
    tempoRatio = 1.0;
}

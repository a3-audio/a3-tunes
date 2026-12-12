// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "Quantize.h"

#include <PathRecorder.h>

#include <algorithm>
#include <cmath>

void Quantize::setOn(bool on)
{
    if (on == isOn)
        return;
    isOn = on;
    changed();
}

bool Quantize::setStep(double beats)
{
    const auto offered = steps();
    if (std::find(offered.begin(), offered.end(), beats) == offered.end())
        return false;
    if (beats != stepBeats)
    {
        stepBeats = beats;
        changed();
    }
    return true;
}

std::vector<double> Quantize::steps()
{
    return PathRecorder::snapChoices();
}

juce::String Quantize::stepName(double beats)
{
    return juce::String(PathRecorder::snapName(beats));
}

std::optional<double> Quantize::pathSnap() const
{
    return isOn ? std::optional<double>(stepBeats) : std::nullopt;
}

double Quantize::placeBeat(double playheadBeat) const
{
    return std::max(0.0, isOn ? std::round(playheadBeat) : playheadBeat);
}

void Quantize::addListener(Listener* listener)
{
    listeners.add(listener);
}

void Quantize::removeListener(Listener* listener)
{
    listeners.remove(listener);
}

void Quantize::changed()
{
    listeners.call([](Listener& l) { l.quantizeChanged(); });
}

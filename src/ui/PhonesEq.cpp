// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "PhonesEq.h"

#include "HeadphoneEq.h"

#include <EQData.h>

namespace
{
constexpr size_t iemIrLength = 2048; // BinauralDecoder's EQ.loadImpulseResponse(..., 2048, ...)
}

void PhonesEq::prepare(double sampleRate, int maxBlock)
{
    if (maxBlock <= 0 || !(sampleRate > 0.0))
        return;
    convolution.prepare({sampleRate, (juce::uint32)maxBlock, 2});
    prepared = true;
}

bool PhonesEq::setCurve(const juce::String& iemName)
{
    if (iemName.isEmpty() || !headphoneeq::known(iemName))
    {
        on.store(false);
        chosen = {};
        return iemName.isEmpty();
    }
    int size = 0;
    const auto* data = EQData::getNamedResource(headphoneeq::resourceName(iemName).toRawUTF8(), size);
    if (data == nullptr || size <= 0)
    {
        on.store(false);
        chosen = {};
        return false;
    }
    convolution.loadImpulseResponse(data, (size_t)size, juce::dsp::Convolution::Stereo::yes,
                                    juce::dsp::Convolution::Trim::no, iemIrLength,
                                    juce::dsp::Convolution::Normalise::no);
    chosen = iemName;
    on.store(true);
    return true;
}

void PhonesEq::process(float* const* pair, int numSamples)
{
    if (!prepared || !on.load(std::memory_order_relaxed) || numSamples <= 0)
        return;
    juce::dsp::AudioBlock<float> block(pair, 2, (size_t)numSamples);
    convolution.process(juce::dsp::ProcessContextReplacing<float>(block));
}

// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <juce_dsp/juce_dsp.h>

#include <atomic>

// The phones' headphone curve (HeadphoneEq.h) on the headphone pair: IEM BinauralDecoder's own
// equalisation, its impulse responses (IEM's EQData) through juce::dsp::Convolution with IEM's settings
// (stereo, not trimmed, 2048 samples, not normalised). IEM applies it behind its binaural decode; here it
// is behind the phones' whole pair (each deck's binaural render and its dry part alike), since the curve
// corrects the headphones, not the decode. No curve: the pair untouched, bit for bit.
//
// Threads: prepare and setCurve on the message thread (the impulse response loads on the convolution's
// own background thread and is swapped in by process); process on the audio thread, no allocation.
class PhonesEq
{
public:
    void prepare(double sampleRate, int maxBlock);
    // IEM's name (HeadphoneEq.h), or empty for none. False, and no curve, for a name IEM has no data for.
    bool setCurve(const juce::String& iemName);
    const juce::String& curve() const { return chosen; }
    // The pair in place.
    void process(float* const* pair, int numSamples);

private:
    juce::dsp::Convolution convolution;
    juce::String chosen;
    std::atomic<bool> on{false};
    bool prepared = false;
};

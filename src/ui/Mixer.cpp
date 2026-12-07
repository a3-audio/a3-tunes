// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "Mixer.h"

#include <Laws.h>

#include <algorithm>
#include <cmath>

namespace
{
constexpr double stageRampSeconds = 0.01; // MAIN, BOOTH and PHONES glide as Core's stages do (10 ms)

// Plain sums, scaled by a gain curve: the planes the strips leave are summed per deck.
void addInto(float* target, const float* source, int numSamples)
{
    juce::FloatVectorOperations::add(target, source, numSamples);
}

// A stage's gain over the block: its glide, or one value (exactly 1 at 0 dB) when it stands.
void stage(juce::LinearSmoothedValue<float>& gain, float target, float* curve, int numSamples)
{
    gain.setTargetValue(target);
    if (!gain.isSmoothing())
    {
        std::fill(curve, curve + numSamples, gain.getTargetValue());
        return;
    }
    for (int i = 0; i < numSamples; ++i)
        curve[i] = gain.getNextValue();
}
} // namespace

Mixer::Mixer()
{
    for (auto& c : controls)
    {
        // Unity and flat: the decks are heard as they were summed before the desk (S3); Core starts
        // at what its desk sends, a laptop has no desk to send anything.
        c.gain.store(1.0f);
        c.volume.store(1.0f);
    }
    for (auto& deck : faders)
        for (auto& fader : deck)
            fader.store(1.0f);
    for (size_t d = 0; d < controls.size(); ++d)
    {
        stereoStrips[d].setSharedFilter(&filters[d]);
        deckStrips[d].setSharedFilter(&filters[d]);
    }
}

float Mixer::stemGain(int deck, int stem) const
{
    return (float)a3::laws::stageGain(faders[(size_t)deck][(size_t)stem].load(std::memory_order_relaxed));
}

void Mixer::prepare(double sampleRate, int maxBlock)
{
    blockSize = std::max(1, maxBlock);
    for (auto& strip : stereoStrips)
        strip.prepare(sampleRate, blockSize);
    for (auto& strip : deckStrips)
        strip.prepare(sampleRate, blockSize);
    deckStripRan.fill(false);
    moving.setSize(2, blockSize);
    steady.setSize(2, blockSize);
    sum.setSize(2, blockSize);
    strip16.setSize(bformatChannels, blockSize);
    gains.setSize(3, blockSize);
    for (auto* stage : {&mainGain, &boothGain, &phonesGain})
        stage->reset(sampleRate, stageRampSeconds);
    mainGain.setCurrentAndTargetValue((float)a3::laws::stageGain(main.load()));
    boothGain.setCurrentAndTargetValue((float)a3::laws::stageGain(booth.load()));
    phonesGain.setCurrentAndTargetValue((float)a3::laws::stageGain(phones.load()));
    for (auto& m : outputMeters)
        m.prepare(sampleRate);
}

// The analog strip at 3D 0 is TRIM -> EQ -> DJ filter -> VOLUME on a pair: moving is exactly 0 and
// steady is the whole signal. Its own controls follow the channel's each block.
void Mixer::runStereoStrip(int deck, const float* const* pair, int numSamples)
{
    auto& strip = stereoStrips[(size_t)deck];
    const auto& from = controls[(size_t)deck];
    auto& to = strip.controls();
    for (auto [target, source] : {std::pair{&to.gain, &from.gain}, {&to.volume, &from.volume}, {&to.eqHigh, &from.eqHigh},
                                  {&to.eqMid, &from.eqMid}, {&to.eqLow, &from.eqLow}, {&to.filterOn, &from.filterOn}})
        target->store(source->load(std::memory_order_relaxed), std::memory_order_relaxed);
    to.threeD.store(0.0f, std::memory_order_relaxed);
    strip.process(pair, moving.getArrayOfWritePointers(), steady.getArrayOfWritePointers(), numSamples);
    for (int side = 0; side < 2; ++side)
    {
        addInto(sum.getWritePointer(side), moving.getReadPointer(side), numSamples);
        addInto(sum.getWritePointer(side), steady.getReadPointer(side), numSamples);
    }
}

void Mixer::mixPairs(const std::array<const float* const*, channels>& pairs, float* const* mainOut, float* const* boothOut,
                     int numSamples)
{
    juce::ScopedNoDenormals noDenormals;
    deckStripRan.fill(false); // the speakers are off: their strips start clean when they return
    sum.clear(0, numSamples);
    for (int d = 0; d < channels; ++d)
        runStereoStrip(d, pairs[(size_t)d], numSamples);

    float* mainCurve = gains.getWritePointer(0);
    float* boothCurve = gains.getWritePointer(1);
    float* phonesCurve = gains.getWritePointer(2);
    stage(mainGain, (float)a3::laws::stageGain(main.load(std::memory_order_relaxed)), mainCurve, numSamples);
    stage(boothGain, (float)a3::laws::stageGain(booth.load(std::memory_order_relaxed)), boothCurve, numSamples);
    stage(phonesGain, (float)a3::laws::stageGain(phones.load(std::memory_order_relaxed)), phonesCurve, numSamples);
    for (int side = 0; side < 2; ++side)
    {
        juce::FloatVectorOperations::multiply(mainOut[side], sum.getReadPointer(side), mainCurve, numSamples);
        if (boothOut != nullptr)
            juce::FloatVectorOperations::multiply(boothOut[side], sum.getReadPointer(side), boothCurve, numSamples);
    }
    meter(Output::main).push(mainOut, numSamples);
    if (boothOut != nullptr)
        meter(Output::booth).push(boothOut, numSamples);
    else
        meterSilence(Output::booth, numSamples);
    // PHONES after MAIN, in place: at its top (exactly 1) the pair is Main bit for bit.
    for (int side = 0; side < 2; ++side)
        juce::FloatVectorOperations::multiply(mainOut[side], phonesCurve, numSamples);
    meter(Output::phones).push(mainOut, numSamples);
}

void Mixer::mixSpatial(const std::array<const float* const*, channels>& bformat,
                       const std::array<const float* const*, channels>& plain, float* const* bus, float* const* plainOut,
                       int numSamples)
{
    juce::ScopedNoDenormals noDenormals;
    sum.clear(0, numSamples);
    for (int ch = 0; ch < bformatChannels; ++ch)
        std::fill(bus[ch], bus[ch] + numSamples, 0.0f);
    for (int d = 0; d < channels; ++d)
    {
        runStereoStrip(d, plain[(size_t)d], numSamples);
        auto& strip = deckStrips[(size_t)d];
        if (!deckStripRan[(size_t)d])
            strip.reset(); // what it held from the last time the speakers played is gone
        deckStripRan[(size_t)d] = true;
        a3::DeckTaps taps{};
        for (int ch = 0; ch < bformatChannels; ++ch)
            taps.postVolume[ch] = strip16.getWritePointer(ch);
        strip.process(bformat[(size_t)d], taps, numSamples, controls[(size_t)d]);
        for (int ch = 0; ch < bformatChannels; ++ch)
            addInto(bus[ch], strip16.getReadPointer(ch), numSamples);
    }

    float* mainCurve = gains.getWritePointer(0);
    stage(mainGain, (float)a3::laws::stageGain(main.load(std::memory_order_relaxed)), mainCurve, numSamples);
    for (int ch = 0; ch < bformatChannels; ++ch)
        juce::FloatVectorOperations::multiply(bus[ch], mainCurve, numSamples);
    for (int side = 0; side < 2; ++side)
        juce::FloatVectorOperations::multiply(plainOut[side], sum.getReadPointer(side), mainCurve, numSamples);
    // W carries the level of a B-format bus (as Core's deck meters read it); MAIN's meter reads the larger
    // of it and the plain pair, sample by sample (the strips are done with `moving`: it is free here).
    for (int side = 0; side < 2; ++side)
    {
        auto* larger = moving.getWritePointer(side);
        for (int i = 0; i < numSamples; ++i)
            larger[i] = std::max(std::abs(plainOut[side][i]), std::abs(bus[0][i]));
    }
    meter(Output::main).push(moving.getArrayOfReadPointers(), numSamples);
    meterSilence(Output::booth, numSamples);
    meterSilence(Output::phones, numSamples);
}

// An output that does not play this block: its meter falls (`steady` is free once the strips ran).
void Mixer::meterSilence(Output output, int numSamples)
{
    steady.clear(0, numSamples);
    meter(output).push(steady.getArrayOfReadPointers(), numSamples);
}

Mixer::Level Mixer::takeChannelLevel(int deck)
{
    const auto pair = stereoStrips[(size_t)deck].meters();
    auto& strip = deckStrips[(size_t)deck];
    const auto pre = strip.preMeterW(), post = strip.postMeterW();
    return {std::max({pair.prePeak[0], pair.prePeak[1], pre.peak}), std::max({pair.postPeak[0], pair.postPeak[1], post.peak})};
}

Mixer::OutputLevel Mixer::takeOutputLevel(Output output)
{
    auto& m = meter(output);
    return {std::max(m.takePeak(0), m.takePeak(1)), std::max(m.rms(0), m.rms(1))};
}

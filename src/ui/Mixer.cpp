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
        zoneStrips[d].setSharedFilter(&filters[d]);
        deckStrips[d].setSharedFilter(&filters[d]);
    }
}

float Mixer::stemGain(int deck, int stem) const
{
    return (float)a3::laws::stageGain(faders[(size_t)deck][(size_t)stem].load(std::memory_order_relaxed));
}

bool Mixer::stemSilenced(int deck, int stem) const
{
    const auto& soloed = solos[(size_t)deck];
    if (mutes[(size_t)deck][(size_t)stem].load(std::memory_order_relaxed))
        return true;
    const bool anySolo = std::any_of(soloed.begin(), soloed.end(),
                                     [](const auto& solo) { return solo.load(std::memory_order_relaxed); });
    return anySolo && !soloed[(size_t)stem].load(std::memory_order_relaxed);
}

void Mixer::prepare(double sampleRate, int maxBlock)
{
    blockSize = std::max(1, maxBlock);
    for (auto& strip : stereoStrips)
        strip.prepare(sampleRate, blockSize);
    for (auto& strip : deckStrips)
        strip.prepare(sampleRate, blockSize);
    for (auto& strip : zoneStrips)
        strip.prepare(sampleRate, blockSize);
    deckStripRan.fill(false);
    moving.setSize(2, blockSize);
    steady.setSize(2, blockSize);
    movingPre.setSize(2, blockSize);
    steadyPre.setSize(2, blockSize);
    sum.setSize(2, blockSize);
    cue.setSize(2, blockSize);
    zoneSum.setSize(2, blockSize);
    loudest.setSize(1, blockSize);
    strip16.setSize(bformatChannels, blockSize);
    gains.setSize(5, blockSize);
    for (auto* stage : {&mainGain, &boothGain, &phonesGain, &mixWeight, &cueWeight})
        stage->reset(sampleRate, stageRampSeconds);
    mixWeight.setCurrentAndTargetValue((float)a3::laws::mixWeight(phonesMix.load()));
    cueWeight.setCurrentAndTargetValue((float)a3::laws::cueWeight(phonesMix.load()));
    mainGain.setCurrentAndTargetValue((float)a3::laws::stageGain(main.load()));
    boothGain.setCurrentAndTargetValue((float)a3::laws::stageGain(booth.load()));
    phonesGain.setCurrentAndTargetValue((float)a3::laws::stageGain(phones.load()));
    for (auto& m : outputMeters)
        m.prepare(sampleRate);
}

// The analog strip at 3D 0 is TRIM -> EQ -> DJ filter -> VOLUME on a pair: moving is exactly 0 and
// steady is the whole signal. Its own controls follow the channel's each block; its output is added
// into `into`'s two channels.
void Mixer::runStrip(a3::ChannelStrip& strip, int deck, const float* const* pair, juce::AudioBuffer<float>& into,
                     int numSamples, juce::AudioBuffer<float>* cueInto)
{
    const auto& from = controls[(size_t)deck];
    auto& to = strip.controls();
    for (auto [target, source] : {std::pair{&to.gain, &from.gain}, {&to.volume, &from.volume}, {&to.eqHigh, &from.eqHigh},
                                  {&to.eqMid, &from.eqMid}, {&to.eqLow, &from.eqLow}, {&to.filterOn, &from.filterOn}})
        target->store(source->load(std::memory_order_relaxed), std::memory_order_relaxed);
    to.threeD.store(0.0f, std::memory_order_relaxed);
    a3::StripBuffers out{{moving.getWritePointer(0), moving.getWritePointer(1)},
                         {steady.getWritePointer(0), steady.getWritePointer(1)}};
    if (cueInto != nullptr)
        for (int side = 0; side < 2; ++side)
        {
            out.movingPreVolume[side] = movingPre.getWritePointer(side);
            out.steadyPreVolume[side] = steadyPre.getWritePointer(side);
        }
    strip.process(pair, out, numSamples);
    for (int side = 0; side < 2; ++side)
    {
        addInto(into.getWritePointer(side), moving.getReadPointer(side), numSamples);
        addInto(into.getWritePointer(side), steady.getReadPointer(side), numSamples);
        if (cueInto == nullptr)
            continue;
        addInto(cueInto->getWritePointer(side), movingPre.getReadPointer(side), numSamples);
        addInto(cueInto->getWritePointer(side), steadyPre.getReadPointer(side), numSamples);
    }
}

// MIX on the phones' pair (Main after MAIN, in place): Main at its weight plus the cue at its, Core's
// law, each gliding 10 ms. Standing at MASTER (weights exactly 1 and 0) the pair is left untouched.
void Mixer::blendCue(float* const* phonesOut, int numSamples)
{
    const auto mix = phonesMix.load(std::memory_order_relaxed);
    float* mixCurve = gains.getWritePointer(3);
    float* cueCurve = gains.getWritePointer(4);
    stage(mixWeight, (float)a3::laws::mixWeight(mix), mixCurve, numSamples);
    stage(cueWeight, (float)a3::laws::cueWeight(mix), cueCurve, numSamples);
    if (!mixWeight.isSmoothing() && !cueWeight.isSmoothing() && mixWeight.getTargetValue() == 1.0f
        && cueWeight.getTargetValue() == 0.0f)
        return;
    for (int side = 0; side < 2; ++side)
    {
        juce::FloatVectorOperations::multiply(phonesOut[side], mixCurve, numSamples);
        juce::FloatVectorOperations::addWithMultiply(phonesOut[side], cue.getReadPointer(side), cueCurve, numSamples);
    }
}

// Each deck's B-format through its channel's DeckStrip, summed into bus (16 channels, written). A strip
// that did not run the last block starts clean: what it held from then is gone.
void Mixer::sumDeckStrips(const std::array<const float* const*, channels>& bformat, float* const* bus, int numSamples)
{
    for (int ch = 0; ch < bformatChannels; ++ch)
        std::fill(bus[ch], bus[ch] + numSamples, 0.0f);
    for (int d = 0; d < channels; ++d)
    {
        auto& strip = deckStrips[(size_t)d];
        if (!deckStripRan[(size_t)d])
            strip.reset();
        deckStripRan[(size_t)d] = true;
        a3::DeckTaps taps{};
        for (int ch = 0; ch < bformatChannels; ++ch)
            taps.postVolume[ch] = strip16.getWritePointer(ch);
        strip.process(bformat[(size_t)d], taps, numSamples, controls[(size_t)d]);
        for (int ch = 0; ch < bformatChannels; ++ch)
            addInto(bus[ch], strip16.getReadPointer(ch), numSamples);
    }
}

// The phones' pair: each deck's pair through its stereo strip, the sum at MAIN, MIX, then PHONES. Stages
// MAIN's and BOOTH's curves for the block (gains' first two channels), which zoneStage applies behind the
// zones' decoders: each glide runs once per block.
void Mixer::mixPhonesPair(const std::array<const float* const*, channels>& pairs, float* const* phonesOut, int numSamples)
{
    sum.clear(0, numSamples);
    cue.clear(0, numSamples);
    for (int d = 0; d < channels; ++d)
        runStrip(stereoStrips[(size_t)d], d, pairs[(size_t)d], sum, numSamples, &cue); // the phones: their cue too

    float* mainCurve = gains.getWritePointer(0);
    float* boothCurve = gains.getWritePointer(1);
    float* phonesCurve = gains.getWritePointer(2);
    stage(mainGain, (float)a3::laws::stageGain(main.load(std::memory_order_relaxed)), mainCurve, numSamples);
    stage(boothGain, (float)a3::laws::stageGain(booth.load(std::memory_order_relaxed)), boothCurve, numSamples);
    stage(phonesGain, (float)a3::laws::stageGain(phones.load(std::memory_order_relaxed)), phonesCurve, numSamples);
    for (int side = 0; side < 2; ++side)
        juce::FloatVectorOperations::multiply(phonesOut[side], sum.getReadPointer(side), mainCurve, numSamples);
    blendCue(phonesOut, numSamples);
    // PHONES after MAIN and MIX, in place: at its top (exactly 1) the pair is that bit for bit.
    for (int side = 0; side < 2; ++side)
        juce::FloatVectorOperations::multiply(phonesOut[side], phonesCurve, numSamples);
    meter(Output::phones).push(phonesOut, numSamples);
}

void Mixer::mixOutputs(const std::array<const float* const*, channels>& pairs, float* const* phonesOut,
                       const std::array<const float* const*, channels>& bformat,
                       const std::array<const float* const*, channels>& dry, ZoneBus zoneBus, int numSamples)
{
    juce::ScopedNoDenormals noDenormals;
    mixPhonesPair(pairs, phonesOut, numSamples);
    sumDeckStrips(bformat, zoneBus.bus, numSamples);
    zoneSum.clear(0, numSamples);
    for (int d = 0; d < channels; ++d)
        runStrip(zoneStrips[(size_t)d], d, dry[(size_t)d], zoneSum, numSamples);
    for (int side = 0; side < 2; ++side)
        juce::FloatVectorOperations::copy(zoneBus.plain[side], zoneSum.getReadPointer(side), numSamples);
}

void Mixer::zoneStage(Output zone, float* const* ports, int numPorts, int numSamples)
{
    const float* curve = gains.getReadPointer(zone == Output::booth ? 1 : 0);
    auto* level = loudest.getWritePointer(0);
    std::fill(level, level + numSamples, 0.0f);
    for (int p = 0; p < numPorts; ++p)
    {
        juce::FloatVectorOperations::multiply(ports[p], curve, numSamples);
        for (int i = 0; i < numSamples; ++i)
            level[i] = std::max(level[i], std::abs(ports[p][i]));
    }
    const float* const both[] = {level, level};
    meter(zone).push(both, numSamples);
}

bool Mixer::zoneSilent(Output zone) const
{
    const auto& level = zone == Output::booth ? booth : main;
    const auto& gain = zone == Output::booth ? boothGain : mainGain;
    return a3::laws::stageGain(level.load(std::memory_order_relaxed)) == 0.0 && !gain.isSmoothing()
           && gain.getCurrentValue() == 0.0f;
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


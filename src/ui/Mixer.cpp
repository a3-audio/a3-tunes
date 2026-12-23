// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "Mixer.h"

#include <Laws.h>

#include <algorithm>
#include <cmath>

namespace
{
constexpr double weightRampSeconds = 0.01; // MIX's two weights and the headphone keys glide as Core's sends do (10 ms)

// Plain sums, scaled by a gain curve: the planes the strips leave are summed per deck.
void addInto(float* target, const float* source, int numSamples)
{
    juce::FloatVectorOperations::add(target, source, numSamples);
}

// A weight over the block: its glide, or one value (exactly 1 at 0 dB) when it stands.
void weightCurve(juce::LinearSmoothedValue<float>& gain, float target, float* curve, int numSamples)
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
        filters[d].law.store((int)a3::FilterLaw::bipolar); // one FILTER knob, off in the centre; Core's desk has HP/LP keys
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
    if (heldBack[(size_t)deck][(size_t)stem].load(std::memory_order_relaxed))
        return true;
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
    weights.setSize(2, blockSize);
    for (auto* weight : {&mixWeight, &cueWeight})
        weight->reset(sampleRate, weightRampSeconds);
    mixWeight.setCurrentAndTargetValue((float)a3::laws::mixWeight(phonesMix.load()));
    cueWeight.setCurrentAndTargetValue((float)a3::laws::cueWeight(phonesMix.load()));
    for (size_t d = 0; d < cueGates.size(); ++d)
    {
        cueGates[d].reset(sampleRate, weightRampSeconds);
        cueGates[d].setCurrentAndTargetValue(cued[d].load() ? 1.0f : 0.0f);
    }
    for (auto* stage : {&mainStage, &boothStage, &phonesStage, &mainOnPhones})
        stage->prepare(sampleRate);
    setStages();
    for (auto& m : outputMeters)
        m.prepare(sampleRate);
}

// The outputs' levels, once a block: MAIN's two stages get the same one.
void Mixer::setStages()
{
    const auto mainLevel = main.load(std::memory_order_relaxed);
    mainStage.set(mainLevel);
    mainOnPhones.set(mainLevel);
    boothStage.set(booth.load(std::memory_order_relaxed));
    phonesStage.set(phones.load(std::memory_order_relaxed));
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
                                  {&to.eqMid, &from.eqMid}, {&to.eqLow, &from.eqLow}})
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
    }
    if (cueInto != nullptr)
        addCue(deck, *cueInto, numSamples);
}

// What the strip left before VOLUME, onto the cue side as far as the channel's headphone key is open: nothing at all
// while it is off, the plain sum while it is on.
void Mixer::addCue(int deck, juce::AudioBuffer<float>& into, int numSamples)
{
    auto& gate = cueGates[(size_t)deck];
    gate.setTargetValue(cued[(size_t)deck].load(std::memory_order_relaxed) ? 1.0f : 0.0f);
    if (!gate.isSmoothing() && gate.getTargetValue() == 0.0f)
        return;
    float* open = weights.getWritePointer(0); // free until blendCue
    weightCurve(gate, gate.getTargetValue(), open, numSamples);
    for (int side = 0; side < 2; ++side)
        for (const auto* pre : {&movingPre, &steadyPre})
            juce::FloatVectorOperations::addWithMultiply(into.getWritePointer(side), pre->getReadPointer(side), open, numSamples);
}

// MIX on the phones' pair (Main after MAIN, in place): Main at its weight plus the cue at its, Core's
// law, each gliding 10 ms. Standing at MASTER (weights exactly 1 and 0) the pair is left untouched.
void Mixer::blendCue(float* const* phonesOut, int numSamples)
{
    const auto mix = phonesMix.load(std::memory_order_relaxed);
    float* mixCurve = weights.getWritePointer(0);
    float* cueCurve = weights.getWritePointer(1);
    weightCurve(mixWeight, (float)a3::laws::mixWeight(mix), mixCurve, numSamples);
    weightCurve(cueWeight, (float)a3::laws::cueWeight(mix), cueCurve, numSamples);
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
    const int carried = busChannelsAsked.load(std::memory_order_relaxed);
    for (int ch = 0; ch < bformatChannels; ++ch)
        std::fill(bus[ch], bus[ch] + numSamples, 0.0f);
    for (int d = 0; d < channels; ++d)
    {
        auto& strip = deckStrips[(size_t)d];
        if (!deckStripRan[(size_t)d])
            strip.reset();
        deckStripRan[(size_t)d] = true;
        strip.setActiveChannels(carried);
        a3::DeckTaps taps{};
        for (int ch = 0; ch < carried; ++ch)
            taps.postVolume[ch] = strip16.getWritePointer(ch);
        strip.process(bformat[(size_t)d], taps, numSamples, controls[(size_t)d]);
        for (int ch = 0; ch < carried; ++ch)
            addInto(bus[ch], strip16.getReadPointer(ch), numSamples);
    }
}

// The phones' pair: each deck's pair through its stereo strip, the sum at MAIN, MIX, then PHONES. Reads
// every output's level for the block; zoneStage applies MAIN's and BOOTH's behind the zones' decoders.
void Mixer::mixPhonesPair(const std::array<const float* const*, channels>& pairs, float* const* phonesOut, int numSamples)
{
    sum.clear(0, numSamples);
    cue.clear(0, numSamples);
    for (int d = 0; d < channels; ++d)
        runStrip(stereoStrips[(size_t)d], d, pairs[(size_t)d], sum, numSamples, &cue); // the phones: their cue too

    setStages();
    for (int side = 0; side < 2; ++side)
        juce::FloatVectorOperations::copy(phonesOut[side], sum.getReadPointer(side), numSamples);
    mainOnPhones.process(phonesOut, numSamples, 2);
    blendCue(phonesOut, numSamples);
    // PHONES after MAIN and MIX, in place: at its top (exactly 1) the pair is that bit for bit.
    phonesStage.process(phonesOut, numSamples, 2);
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
    stageOf(zone).process(ports, numSamples, numPorts);
    auto* level = loudest.getWritePointer(0);
    std::fill(level, level + numSamples, 0.0f);
    for (int p = 0; p < numPorts; ++p)
        for (int i = 0; i < numSamples; ++i)
            level[i] = std::max(level[i], std::abs(ports[p][i]));
    const float* const both[] = {level, level};
    meter(zone).push(both, numSamples);
}

bool Mixer::zoneSilent(Output zone) const
{
    const auto& level = zone == Output::booth ? booth : main;
    const auto& stage = zone == Output::booth ? boothStage : mainStage;
    return a3::laws::isSilent(level.load(std::memory_order_relaxed)) && stage.silent();
}

// An output that does not play this block: its meter falls (`steady` is free once the strips ran), a zone's
// stage runs on. The phones' stage has run already: they are mixed every block.
void Mixer::meterSilence(Output output, int numSamples)
{
    steady.clear(0, numSamples);
    if (output != Output::phones)
        stageOf(output).process(steady.getArrayOfWritePointers(), numSamples, 1);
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


// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "ui/PhonesEq.h"
#include "ui/HeadphoneEq.h"

#include <EQData.h>

#include <gtest/gtest.h>

#include <algorithm>

#include <juce_audio_formats/juce_audio_formats.h>

#include <chrono>
#include <cmath>
#include <thread>

namespace
{
constexpr double rate = 44100.0;
constexpr int block = 128;

// IEM's impulse response for a curve, as its WAV holds it (both sides).
juce::AudioBuffer<float> iemCurve(const juce::String& iemName)
{
    int size = 0;
    const auto* data = EQData::getNamedResource(headphoneeq::resourceName(iemName).toRawUTF8(), size);
    juce::WavAudioFormat wav;
    std::unique_ptr<juce::AudioFormatReader> reader(
        wav.createReaderFor(new juce::MemoryInputStream(data, (size_t)size, false), true));
    juce::AudioBuffer<float> ir((int)reader->numChannels, (int)reader->lengthInSamples);
    reader->read(&ir, 0, ir.getNumSamples(), 0, true, true);
    return ir;
}

// Silence until the convolution has swapped the curve in (it loads on its own thread, then crossfades).
void settle(PhonesEq& eq)
{
    juce::AudioBuffer<float> quiet(2, block);
    for (int i = 0; i < 200; ++i)
    {
        quiet.clear();
        eq.process(quiet.getArrayOfWritePointers(), block);
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
}
} // namespace

TEST(PhonesEq, EveryCurveHasIemsData)
{
    for (const auto& model : headphoneeq::models())
    {
        int size = 0;
        EXPECT_NE(EQData::getNamedResource(headphoneeq::resourceName(model.iemName).toRawUTF8(), size), nullptr)
            << model.iemName;
    }
}

TEST(PhonesEq, NoCurveLeavesThePairBitForBit)
{
    PhonesEq eq;
    eq.prepare(rate, block);
    EXPECT_TRUE(eq.setCurve(""));
    juce::AudioBuffer<float> pair(2, block);
    juce::Random random(3);
    for (int c = 0; c < 2; ++c)
        for (int i = 0; i < block; ++i)
            pair.setSample(c, i, random.nextFloat() - 0.5f);
    juce::AudioBuffer<float> before(pair);
    eq.process(pair.getArrayOfWritePointers(), block);
    for (int c = 0; c < 2; ++c)
        for (int i = 0; i < block; ++i)
            ASSERT_EQ(pair.getSample(c, i), before.getSample(c, i));
}

TEST(PhonesEq, AnUnknownCurveIsRefusedAndNone)
{
    PhonesEq eq;
    eq.prepare(rate, block);
    EXPECT_FALSE(eq.setCurve("Koss-PortaPro"));
    EXPECT_TRUE(eq.curve().isEmpty());
}

// Magnitude in dB at `hz` of a response sampled at `sampleRate` (one DFT bin, any frequency).
double magnitudeDb(const float* x, int n, double sampleRate, double hz)
{
    double re = 0.0, im = 0.0;
    for (int i = 0; i < n; ++i)
    {
        const auto phase = 2.0 * juce::MathConstants<double>::pi * hz * i / sampleRate;
        re += x[i] * std::cos(phase);
        im -= x[i] * std::sin(phase);
    }
    return 20.0 * std::log10(std::max(1.0e-12, std::sqrt(re * re + im * im)));
}

// An impulse through a curve has IEM's response for it, each side its own: the same magnitude at every
// frequency checked (IEM's data is at 48 kHz; the convolution plays it at the engine's 44.1 kHz).
TEST(PhonesEq, ACurveIsIemsResponse)
{
    const juce::String model = "Sennheiser-HD650";
    PhonesEq eq;
    eq.prepare(rate, block);
    ASSERT_TRUE(eq.setCurve(model));
    EXPECT_EQ(eq.curve(), model);
    settle(eq);
    const auto ir = iemCurve(model);
    ASSERT_EQ(ir.getNumChannels(), 2);
    constexpr int length = 32 * block;
    juce::AudioBuffer<float> response(2, length);
    response.clear();
    for (int at0 = 0; at0 < length; at0 += block)
    {
        juce::AudioBuffer<float> pair(2, block);
        pair.clear();
        if (at0 == 0)
            for (int c = 0; c < 2; ++c)
                pair.setSample(c, 0, 1.0f);
        eq.process(pair.getArrayOfWritePointers(), block);
        for (int c = 0; c < 2; ++c)
            response.copyFrom(c, at0, pair, c, 0, block);
    }
    // IEM's curves are 48 kHz responses of 2048 taps; at 44.1 kHz JUCE's Convolution resamples them, as it
    // does inside IEM's BinauralDecoder at that rate (the same load call). Below ~500 Hz, where a curve
    // turns within a few bins, the resampled response is up to 3 dB off the 48 kHz one (measured: HD650,
    // 100 Hz); above it the two agree within 1.5 dB.
    for (int c = 0; c < 2; ++c)
        for (const double hz : {1000.0, 4000.0, 9000.0})
            EXPECT_NEAR(magnitudeDb(response.getReadPointer(c), length, rate, hz),
                        magnitudeDb(ir.getReadPointer(c), std::min(ir.getNumSamples(), 2048), 48000.0, hz), 1.5)
                << "side " << c << " at " << hz << " Hz";
    EXPECT_GT(std::abs(magnitudeDb(response.getReadPointer(0), length, rate, 9000.0)
                       - magnitudeDb(response.getReadPointer(0), length, rate, 1000.0)),
              0.5)
        << "the curve is not flat (else the test proves nothing)";
}

// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
// Tunes' speaker path against a3-core's decoder itself (a3::ZoneDecoder, as the Core runs it):
// the same B-format in, the same samples out on the same channels.
#include "ui/SpeakerDecoder.h"
#include "SpeakerFixtures.h"

#include <SpatialLaw.h>

#include <gtest/gtest.h>

#include <algorithm>
#include <iterator>
#include <vector>

namespace
{
constexpr double rate = 44100.0;
constexpr int block = 128;
constexpr int frames = 4096;
// Calls of uneven length, so the offsets into the output are exercised.
constexpr int calls[] = {128, 61, 128, 3, 128, 64};

// A 0.5 impulse on each ACN channel in turn, 192 samples apart, then seeded noise on all 16.
juce::AudioBuffer<float> knownBformat()
{
    juce::AudioBuffer<float> bus(SpeakerDecoder::busChannels, frames);
    bus.clear();
    for (int c = 0; c < SpeakerDecoder::busChannels; ++c)
        bus.setSample(c, 16 + c * 192, 0.5f);
    juce::Random random(1504);
    for (int c = 0; c < SpeakerDecoder::busChannels; ++c)
        for (int i = 3200; i < frames; ++i)
            bus.setSample(c, i, 0.2f * (2.0f * random.nextFloat() - 1.0f));
    return bus;
}

// Walks `frames` in the uneven calls, handing each its start and length.
template <typename Call> void inCalls(Call call)
{
    int at = 0;
    for (size_t k = 0; at < frames; k = (k + 1) % std::size(calls))
    {
        const auto count = std::min(calls[k], frames - at);
        call(at, count);
        at += count;
    }
}

// What a3-core's decoder makes of the bus: ZoneDecoder::process, then emit onto the ports in order.
juce::AudioBuffer<float> coreDecodes(const juce::File& layout, const juce::AudioBuffer<float>& in, int channels)
{
    juce::String error;
    const auto design = a3::loadZone(layout, "main", error);
    EXPECT_TRUE(design.has_value()) << error;
    a3::ZoneDecoder zone(*design, "main");
    zone.prepare(rate, block);
    juce::AudioBuffer<float> out(channels, frames), chunk(SpeakerDecoder::busChannels, block);
    out.clear();
    inCalls([&](int at, int count) {
        for (int c = 0; c < SpeakerDecoder::busChannels; ++c)
            chunk.copyFrom(c, 0, in, c, at, count);
        zone.process(chunk, count);
        zone.emit(out.getArrayOfWritePointers(), out.getNumChannels(), at, count);
    });
    return out;
}

// The same through Tunes' SpeakerDecoder, as the preview drives it.
juce::AudioBuffer<float> tunesDecodes(const juce::File& layout, const juce::AudioBuffer<float>& in, int channels)
{
    juce::String error;
    auto speakers = SpeakerDecoder::load(layout, error);
    EXPECT_NE(speakers, nullptr) << error;
    speakers->prepare(rate, block);
    juce::AudioBuffer<float> out(channels, frames);
    for (int c = 0; c < channels; ++c)
        juce::FloatVectorOperations::fill(out.getWritePointer(c), 9.0f, frames); // what writeTo must clear
    inCalls([&](int at, int count) {
        for (int c = 0; c < SpeakerDecoder::busChannels; ++c)
            speakers->bus().copyFrom(c, 0, in, c, at, count);
        speakers->decode(count);
        speakers->writeTo(out, at, count);
    });
    return out;
}

void expectSameSamples(const juce::AudioBuffer<float>& tunes, const juce::AudioBuffer<float>& core, int ports)
{
    ASSERT_EQ(tunes.getNumChannels(), core.getNumChannels());
    for (int c = 0; c < core.getNumChannels(); ++c)
    {
        double energy = 0.0;
        for (int i = 0; i < frames; ++i)
        {
            ASSERT_EQ(tunes.getSample(c, i), core.getSample(c, i)) << "channel " << c + 1 << ", frame " << i;
            energy += (double)core.getSample(c, i) * core.getSample(c, i);
        }
        if (c < ports)
            EXPECT_GT(energy, 1e-3) << "port " << c + 1 << " carries the decode";
        else
            EXPECT_EQ(energy, 0.0) << "channel " << c + 1 << " is past the layout's ports";
    }
}
} // namespace

TEST(SpeakerDecoder, GoldenDefaultFourOneIsTheCoresDecodeSampleForSample)
{
    const auto layout = speakerfix::layoutFixture("default-4.1");
    const auto in = knownBformat();
    expectSameSamples(tunesDecodes(layout, in, 8), coreDecodes(layout, in, 8), 5);
}

TEST(SpeakerDecoder, GoldenBoothSixOneIsTheCoresDecodeSampleForSample)
{
    const auto layout = speakerfix::layoutFixture("booth-6.1");
    const auto in = knownBformat();
    expectSameSamples(tunesDecodes(layout, in, 9), coreDecodes(layout, in, 9), 7);
}

TEST(SpeakerDecoder, ItsOutputsAreTheZonesPortsInTheCoresOrderAndNames)
{
    juce::String error;
    const auto four = SpeakerDecoder::load(speakerfix::layoutFixture("default-4.1"), error);
    ASSERT_NE(four, nullptr) << error;
    EXPECT_EQ(four->outputs(), 5);
    EXPECT_EQ(four->outputNames(), juce::StringArray({"SUB", "T1", "T2", "T3", "T4"}));
    EXPECT_EQ(four->portNames(), juce::StringArray({"main_sub", "main_top_1", "main_top_2", "main_top_3", "main_top_4"}))
        << "the speakers' JACK ports read like the Core's";
    const auto six = SpeakerDecoder::load(speakerfix::layoutFixture("booth-6.1"), error);
    ASSERT_NE(six, nullptr) << error;
    EXPECT_EQ(six->outputs(), 7);
    EXPECT_EQ(six->portNames().size(), 7);
    EXPECT_EQ(six->portNames()[6], "main_top_6");
}

TEST(SpeakerDecoder, ALayoutThatCannotBeReadIsRefusedByFile)
{
    juce::String error;
    EXPECT_EQ(SpeakerDecoder::load(juce::File("/nonexistent/layout"), error), nullptr);
    EXPECT_TRUE(error.startsWith("main.parameters.json: file is missing in /nonexistent/layout")) << error;
}

// The front encoder is IEM's StereoEncoder at azimuth 0, elevation 0, width 60, times the deck's
// bus trim: the original sits where a stem sits at its home pose.
TEST(SpeakerDecoder, TheFrontEncoderIsAStemAtItsHomePose)
{
    juce::String error;
    auto speakers = SpeakerDecoder::load(speakerfix::layoutFixture("default-4.1"), error);
    ASSERT_NE(speakers, nullptr) << error;
    speakers->prepare(rate, block);
    auto reference = a3::IemNode::create(a3::IemKind::stereoEncoder, 2, SpeakerDecoder::busChannels);
    ASSERT_NE(reference, nullptr);
    reference->setStereoPose({0.0f, 0.0f, 0.0f, 60.0f});
    reference->prepare(rate, block);

    juce::Random random(77);
    std::vector<float> left(block), right(block);
    juce::AudioBuffer<float> io(SpeakerDecoder::busChannels, block);
    for (int b = 0; b < 8; ++b)
    {
        for (int i = 0; i < block; ++i)
        {
            left[(size_t)i] = 0.3f * (2.0f * random.nextFloat() - 1.0f);
            right[(size_t)i] = 0.3f * (2.0f * random.nextFloat() - 1.0f);
        }
        speakers->encodeFront(left.data(), right.data(), block);
        io.clear();
        io.copyFrom(0, 0, left.data(), block);
        io.copyFrom(1, 0, right.data(), block);
        reference->process(io);
        for (int c = 0; c < SpeakerDecoder::busChannels; ++c)
            for (int i = 0; i < block; ++i)
                ASSERT_EQ(speakers->bus().getSample(c, i), io.getSample(c, i) * spatial::trim)
                    << "block " << b << ", channel " << c << ", frame " << i;
    }
}

// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
// Tunes' speaker path against a3-core's decoder itself (a3::ZoneDecoder, as the Core runs it):
// the same B-format in, the same samples out on the same channels.
#include "ui/SpeakerDecoder.h"
#include "SpeakerFixtures.h"
#include "TinyA3mkv.h"

#include <SpatialLaw.h>

#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <iostream>
#include <iterator>
#include <optional>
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
juce::AudioBuffer<float> coreDecodes(const juce::File& layout, const juce::AudioBuffer<float>& in, int channels,
                                     const juce::String& zoneName = "main")
{
    juce::String error;
    const auto design = a3::loadZone(layout, zoneName, error);
    EXPECT_TRUE(design.has_value()) << error;
    a3::ZoneDecoder zone(*design, zoneName);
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

// The same through Tunes' SpeakerDecoder, as the preview drives it (the Booth's: loadBooth).
juce::AudioBuffer<float> tunesDecodes(const juce::File& layout, const juce::AudioBuffer<float>& in, int channels,
                                      bool booth = false, const ZoneTuning& tuning = {})
{
    juce::String error;
    auto speakers = booth ? SpeakerDecoder::loadBooth(layout, error, tuning) : SpeakerDecoder::load(layout, error, tuning);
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

// A Core variant with a booth zone of its own: Default 4.1 as main, the 6.1 as booth (sub on 1, six
// tops on 2-6 and 9), as a3-core's REAPER booth variant has it.
juce::File variantWithBooth(const juce::File& root)
{
    const auto variant = root.getChildFile("club");
    speakerfix::copyLayout("default-4.1", variant);
    const auto six = speakerfix::layoutFixture("booth-6.1");
    EXPECT_TRUE(six.getChildFile("main.decoder.json").copyFileTo(variant.getChildFile("booth.decoder.json")));
    EXPECT_TRUE(six.getChildFile("main.parameters.json").copyFileTo(variant.getChildFile("booth.parameters.json")));
    return variant;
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
        speakers->encodeStatic(left.data(), right.data(), block);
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

namespace
{
std::unique_ptr<SpeakerDecoder> panned(StaticPan pan, int order = 3, const juce::String& layout = "default-4.1", bool sub = true,
                                       std::optional<int> weights = std::nullopt)
{
    ZoneTuning tuning;
    tuning.staticPan = pan;
    tuning.order = order;
    tuning.sub = sub;
    tuning.weights = weights;
    juce::String error;
    auto speakers = SpeakerDecoder::load(speakerfix::layoutFixture(layout), error, tuning);
    EXPECT_NE(speakers, nullptr) << error;
    if (speakers != nullptr)
        speakers->prepare(rate, block);
    return speakers;
}

// Pink noise (Kellet's three-pole filter) of a fixed seed.
std::vector<float> pinkNoise(int count, int seed)
{
    juce::Random random(seed);
    std::vector<float> pink((size_t)count);
    float a = 0.0f, b = 0.0f, c = 0.0f;
    for (auto& sample : pink)
    {
        const auto white = 2.0f * random.nextFloat() - 1.0f;
        a = 0.99765f * a + white * 0.0990460f;
        b = 0.96300f * b + white * 0.2965164f;
        c = 0.57000f * c + white * 1.0526913f;
        sample = 0.05f * (a + b + c + white * 0.1848f);
    }
    return pink;
}

// The pair through the static pan and the decoder: each output's energy.
std::vector<double> playedEnergies(SpeakerDecoder& speakers, const std::vector<float>& left, const std::vector<float>& right)
{
    std::vector<double> energies((size_t)speakers.outputs(), 0.0);
    juce::AudioBuffer<float> out(speakers.outputs(), block);
    for (int at = 0; at + block <= (int)left.size(); at += block)
    {
        speakers.encodeStatic(left.data() + at, right.data() + at, block);
        speakers.decode(block);
        speakers.writeTo(out, 0, block);
        for (int p = 0; p < speakers.outputs(); ++p)
            for (int i = 0; i < block; ++i)
                energies[(size_t)p] += (double)out.getSample(p, i) * out.getSample(p, i);
    }
    return energies;
}

double sumOf(const std::vector<double>& values)
{
    double sum = 0.0;
    for (const auto v : values)
        sum += v;
    return sum;
}
} // namespace

// MONO is W alone, from left plus right; SIDES is W and Y, from sum and difference, left positive as IEM's encoder
// has a source at +90 degrees; every other channel is exactly 0, whatever the bus held before.
TEST(SpeakerDecoder, MonoFillsWAndSidesFillsWAndY)
{
    std::vector<float> left(block), right(block);
    juce::Random random(79);
    for (int i = 0; i < block; ++i)
    {
        left[(size_t)i] = random.nextFloat() - 0.5f;
        right[(size_t)i] = random.nextFloat() - 0.5f;
    }
    for (const auto pan : {StaticPan::mono, StaticPan::sides})
    {
        const auto speakers = panned(pan);
        ASSERT_NE(speakers, nullptr);
        const auto gain = speakers->staticGain() * spatial::trim;
        for (int c = 0; c < SpeakerDecoder::busChannels; ++c)
            juce::FloatVectorOperations::fill(speakers->bus().getWritePointer(c), 9.0f, block);
        speakers->encodeStatic(left.data(), right.data(), block);
        for (int i = 0; i < block; ++i)
        {
            const auto l = left[(size_t)i], r = right[(size_t)i];
            ASSERT_NEAR(speakers->bus().getSample(0, i), gain * (l + r), 1e-6f);
            ASSERT_NEAR(speakers->bus().getSample(1, i), pan == StaticPan::sides ? gain * (l - r) : 0.0f, 1e-6f);
            for (int c = pan == StaticPan::sides ? 2 : 1; c < SpeakerDecoder::busChannels; ++c)
                ASSERT_EQ(speakers->bus().getSample(c, i), 0.0f) << "channel " << c;
        }
    }

    // The sign, from IEM itself: a wave from the left.
    auto encoder = a3::IemNode::create(a3::IemKind::stereoEncoder, 2, SpeakerDecoder::busChannels);
    encoder->setStereoPose({90.0f, 0.0f, 0.0f, 0.0f});
    encoder->prepare(rate, block);
    juce::AudioBuffer<float> io(SpeakerDecoder::busChannels, block);
    io.clear();
    juce::FloatVectorOperations::fill(io.getWritePointer(0), 1.0f, block);
    encoder->process(io);
    EXPECT_NEAR(io.getSample(0, block - 1), 1.0f, 1e-5f);
    EXPECT_NEAR(io.getSample(1, block - 1), 1.0f, 1e-5f) << "Y is positive to the left";
    EXPECT_NEAR(io.getSample(3, block - 1), 0.0f, 1e-5f);

    const auto sides = panned(StaticPan::sides);
    const std::vector<float> one(block, 0.5f), none(block, 0.0f);
    sides->encodeStatic(one.data(), none.data(), block);
    EXPECT_GT(sides->bus().getSample(1, 0), 0.0f);
    sides->encodeStatic(none.data(), one.data(), block);
    EXPECT_LT(sides->bus().getSample(1, 0), 0.0f);
}

// A mono signal has the same power over the tops in all three, at every order and weight: the gain is the layout's
// own (staticGain), printed. The sub plays W only, so MONO and SIDES raise it by that gain against FRONT.
TEST(SpeakerDecoder, AMonoSignalIsAsLoudInEveryStaticPan)
{
    const auto pink = pinkNoise((int)rate, 80);
    for (const auto* layout : {"default-4.1", "booth-6.1"})
        for (int order : {3, 2, 1})
            for (int weights : {0, 1, 2})
            {
                const auto front = panned(StaticPan::front, order, layout, false, weights);
                const auto reference = sumOf(playedEnergies(*front, pink, pink));
                ASSERT_GT(reference, 0.0);
                for (const auto pan : {StaticPan::mono, StaticPan::sides})
                {
                    const auto speakers = panned(pan, order, layout, false, weights);
                    EXPECT_NEAR(10.0 * std::log10(sumOf(playedEnergies(*speakers, pink, pink)) / reference), 0.0, 0.01)
                        << layout << ", order " << order << ", weights " << weights;
                    if (pan == StaticPan::mono)
                        std::cout << layout << " order " << order << " weights " << weights << ": static gain "
                                  << speakers->staticGain() << " (" << 20.0 * std::log10(speakers->staticGain()) << " dB)"
                                  << std::endl;
                }
            }

    // With its sub: the tops alike, the sub up by the gain.
    const auto front = panned(StaticPan::front), mono = panned(StaticPan::mono);
    const auto a = playedEnergies(*front, pink, pink), b = playedEnergies(*mono, pink, pink);
    EXPECT_NEAR(10.0 * std::log10((sumOf(b) - b[0]) / (sumOf(a) - a[0])), 0.0, 0.01);
    EXPECT_NEAR(10.0 * std::log10(b[0] / a[0]), 20.0 * std::log10(mono->staticGain()), 0.01);
}

// On the square of four: MONO is the same on every box; under SIDES the left ones carry the left, the right ones the
// right, front and back alike.
TEST(SpeakerDecoder, SidesPlaysLeftOnTheLeftBoxesAndMonoOnAllAlike)
{
    std::vector<a3::Loudspeaker> tops;
    for (const auto& speaker : speakerfix::loudspeakersOf("default-4.1"))
        if (!speaker.imaginary)
            tops.push_back(speaker);
    const auto pink = pinkNoise((int)rate / 4, 81);
    const std::vector<float> silent(pink.size(), 0.0f);
    const auto mono = playedEnergies(*panned(StaticPan::mono, 3, "default-4.1", false), pink, silent);
    const auto left = playedEnergies(*panned(StaticPan::sides, 3, "default-4.1", false), pink, silent);
    const auto right = playedEnergies(*panned(StaticPan::sides, 3, "default-4.1", false), silent, pink);
    ASSERT_EQ(tops.size(), 4u);
    ASSERT_EQ(mono.size(), 4u);
    std::vector<double> near, far;
    for (size_t p = 0; p < tops.size(); ++p)
    {
        std::cout << "azimuth " << tops[p].azimuth << ": mono " << mono[p] << ", left only " << left[p] << ", right only " << right[p]
                  << std::endl;
        EXPECT_NEAR(10.0 * std::log10(mono[p] / mono[0]), 0.0, 0.5);
        const bool onTheLeft = std::sin(juce::degreesToRadians(tops[p].azimuth)) > 0.0f;
        EXPECT_GT(onTheLeft ? left[p] : right[p], 2.0 * (onTheLeft ? right[p] : left[p])) << "output " << p + 1;
        (onTheLeft ? near : far).push_back(left[p]);
    }
    ASSERT_EQ(near.size(), 2u);
    EXPECT_NEAR(10.0 * std::log10(near[0] / near[1]), 0.0, 0.5) << "front and back alike";
    EXPECT_NEAR(10.0 * std::log10(far[0] / far[1]), 0.0, 0.5);
}

// The Booth's decoder is the Core's: a variant's booth zone (booth.decoder.json and booth.parameters.json),
// decoded by a3-library's ZoneDecoder as a3-core decodes its booth, sample for sample; ports named booth_*.
TEST(SpeakerDecoder, TheBoothOfAVariantIsTheCoresBoothZoneSampleForSample)
{
    tiny::TempDir temp;
    const auto variant = variantWithBooth(temp.dir);
    const auto in = knownBformat();
    expectSameSamples(tunesDecodes(variant, in, 9, true), coreDecodes(variant, in, 9, "booth"), 7);

    juce::String error;
    const auto booth = SpeakerDecoder::loadBooth(variant, error);
    ASSERT_NE(booth, nullptr) << error;
    EXPECT_EQ(booth->zoneName(), "booth");
    EXPECT_EQ(booth->outputs(), 7);
    EXPECT_EQ(booth->portNames()[0], "booth_sub");
    EXPECT_EQ(booth->portNames()[6], "booth_top_6");
}

// A layout of Tunes' own has only a main zone (the layout editor writes that one): for the Booth it is
// decoded by that zone, with the Booth's port names.
TEST(SpeakerDecoder, ALayoutWithoutABoothZoneIsDecodedForTheBoothByItsMainZone)
{
    const auto layout = speakerfix::layoutFixture("default-4.1");
    const auto in = knownBformat();
    expectSameSamples(tunesDecodes(layout, in, 8, true), coreDecodes(layout, in, 8, "main"), 5);

    juce::String error;
    const auto booth = SpeakerDecoder::loadBooth(layout, error);
    ASSERT_NE(booth, nullptr) << error;
    EXPECT_EQ(booth->zoneName(), "main");
    EXPECT_EQ(booth->portNames(),
              juce::StringArray({"booth_sub", "booth_top_1", "booth_top_2", "booth_top_3", "booth_top_4"}));
}

// writePortsTo puts the ports on out's channels from `first` on and leaves every other channel as it was
// (the Booth plays beside Main in one buffer); a port past out's last channel is not written.
TEST(SpeakerDecoder, WritePortsToFillsItsChannelsAndLeavesTheRest)
{
    juce::String error;
    auto speakers = SpeakerDecoder::loadBooth(speakerfix::layoutFixture("default-4.1"), error);
    ASSERT_NE(speakers, nullptr) << error;
    speakers->prepare(rate, block);
    const auto in = knownBformat();
    for (int c = 0; c < SpeakerDecoder::busChannels; ++c)
        speakers->bus().copyFrom(c, 0, in, c, 3200, block);
    speakers->decode(block);

    juce::AudioBuffer<float> out(8, block);
    for (int c = 0; c < 8; ++c)
        juce::FloatVectorOperations::fill(out.getWritePointer(c), 9.0f, block);
    speakers->writePortsTo(out, 5, 0, block);
    for (int c = 0; c < 5; ++c)
        EXPECT_EQ(out.getSample(c, 17), 9.0f) << "channel " << c + 1 << " is not the Booth's";
    juce::AudioBuffer<float> reference(5, block);
    speakers->writeTo(reference, 0, block);
    for (int p = 0; p < 3; ++p)
        for (int i = 0; i < block; ++i)
            ASSERT_EQ(out.getSample(5 + p, i), reference.getSample(p, i)) << "port " << p + 1;
}

// What a3-core's decoder makes of the bus with the layout's parameters edited as Settings tunes a zone:
// SimpleDecoder's weights, the sub off (swMode 0, the layout read again without it), the crossover on the
// sub's low pass and the tops' high pass.
juce::AudioBuffer<float> coreDecodesTuned(const juce::File& layout, const juce::AudioBuffer<float>& in, int channels,
                                          int weights, bool sub, float crossoverHz, int order = 3)
{
    juce::String error;
    auto design = a3::loadZone(layout, "main", error);
    EXPECT_TRUE(design.has_value()) << error;
    auto parameters = design->parameters.clone();
    auto* values = parameters.getDynamicObject();
    values->setProperty("weights", weights);
    values->setProperty("inputOrderSetting", a3::iemOrderSetting(order));
    if (!sub)
        values->setProperty("swMode", 0);
    values->setProperty("lowPassFrequency", crossoverHz);
    values->setProperty("highPassFrequency", crossoverHz);
    // The Core's layout with that weight, as its SPEAKERS page writes it: IEM's file names it too.
    auto decoderJson = juce::JSON::parse(design->layout.decoderJson);
    const char* const names[] = {"none", "maxrE", "inPhase"};
    decoderJson["Decoder"].getDynamicObject()->setProperty("Weights", names[weights]);
    auto layoutRead = a3::parseLayout(juce::JSON::toString(decoderJson), parameters, error);
    EXPECT_TRUE(layoutRead.has_value()) << error;
    a3::ZoneDecoder zone(a3::ZoneDesign{*layoutRead, parameters}, "main");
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

// Settings' weight, sub and crossover reach IEM's decoder: Tunes decodes the layout as the Core would with
// those parameters, sample for sample.
TEST(SpeakerDecoder, ATunedZoneIsTheCoresDecodeWithThoseParameters)
{
    const auto layout = speakerfix::layoutFixture("default-4.1");
    const auto in = knownBformat();
    const ZoneTuning maxReAt90{1, true, 90.0f};
    expectSameSamples(tunesDecodes(layout, in, 8, false, maxReAt90), coreDecodesTuned(layout, in, 8, 1, true, 90.0f), 5);
    const ZoneTuning basicWithoutSub{0, false, 150.0f};
    expectSameSamples(tunesDecodes(layout, in, 8, false, basicWithoutSub), coreDecodesTuned(layout, in, 8, 0, false, 150.0f),
                      4);
}

// A zone's order: the Core's decoder at that order, sample for sample, and it reads only the order's channels: what
// the bus carries past them (another output's order) is not heard.
TEST(SpeakerDecoder, AZoneDecodesAtItsOrderAndReadsOnlyThoseChannels)
{
    const auto layout = speakerfix::layoutFixture("default-4.1");
    const auto in = knownBformat();
    for (int order : {2, 1})
    {
        const ZoneTuning tuning{1, true, 90.0f, order};
        const auto heard = tunesDecodes(layout, in, 8, false, tuning);
        expectSameSamples(heard, coreDecodesTuned(layout, in, 8, 1, true, 90.0f, order), 5);
        auto cut = in;
        for (int c = ambisonic::channelsOf(order); c < SpeakerDecoder::busChannels; ++c)
            cut.clear(c, 0, frames);
        expectSameSamples(heard, tunesDecodes(layout, cut, 8, false, tuning), 5);
        // The order alone, the layout's own weight and crossover kept.
        expectSameSamples(tunesDecodes(layout, in, 8, false, ZoneTuning{std::nullopt, true, 0.0f, order}),
                          coreDecodesTuned(layout, in, 8, 2, true, 150.0f, order), 5);

        juce::String error;
        const auto speakers = SpeakerDecoder::load(layout, error, tuning);
        ASSERT_NE(speakers, nullptr) << error;
        EXPECT_EQ(speakers->order(), order);
        EXPECT_EQ(speakers->channelsRead(), order == 2 ? 9 : 4);
    }
}

TEST(SpeakerDecoder, AnOrderIemsBusDoesNotCarryIsRefused)
{
    for (int order : {0, 4})
    {
        juce::String error;
        EXPECT_EQ(SpeakerDecoder::load(speakerfix::layoutFixture("default-4.1"), error, ZoneTuning{std::nullopt, true, 0.0f, order}), nullptr);
        EXPECT_TRUE(error.contains("order")) << error;
    }
}

// The front encoder at the zone's order: order 3's first channels bit for bit, silence past them.
TEST(SpeakerDecoder, TheFrontIsEncodedAtTheZonesOrder)
{
    const auto encoded = [](int order) {
        juce::String error;
        auto speakers = SpeakerDecoder::load(speakerfix::layoutFixture("default-4.1"), error, ZoneTuning{std::nullopt, true, 0.0f, order});
        EXPECT_NE(speakers, nullptr) << error;
        speakers->prepare(rate, block);
        std::vector<float> left(block), right(block);
        juce::Random random(78);
        for (int i = 0; i < block; ++i)
        {
            left[(size_t)i] = 0.3f * (2.0f * random.nextFloat() - 1.0f);
            right[(size_t)i] = 0.3f * (2.0f * random.nextFloat() - 1.0f);
        }
        speakers->encodeStatic(left.data(), right.data(), block);
        return juce::AudioBuffer<float>(speakers->bus());
    };
    const auto three = encoded(3);
    for (int order : {2, 1})
    {
        const auto lower = encoded(order);
        for (int c = 0; c < SpeakerDecoder::busChannels; ++c)
            for (int i = 0; i < block; ++i)
                ASSERT_EQ(lower.getSample(c, i), c < ambisonic::channelsOf(order) ? three.getSample(c, i) : 0.0f)
                    << "order " << order << ", channel " << c << ", frame " << i;
    }
}

TEST(SpeakerDecoder, WithoutTheSubTheZoneHasNoSubPort)
{
    juce::String error;
    const auto four = SpeakerDecoder::load(speakerfix::layoutFixture("default-4.1"), error, ZoneTuning{std::nullopt, false, 0.0f});
    ASSERT_NE(four, nullptr) << error;
    EXPECT_EQ(four->outputs(), 4);
    EXPECT_EQ(four->portNames(), juce::StringArray({"main_top_1", "main_top_2", "main_top_3", "main_top_4"}));
    const auto booth = SpeakerDecoder::loadBooth(speakerfix::layoutFixture("default-4.1"), error, ZoneTuning{std::nullopt, false, 0.0f});
    ASSERT_NE(booth, nullptr) << error;
    EXPECT_EQ(booth->portNames()[0], "booth_top_1");
}

// A different weight changes what plays (else the control would do nothing).
TEST(SpeakerDecoder, TheWeightChangesTheDecode)
{
    const auto layout = speakerfix::layoutFixture("default-4.1");
    const auto in = knownBformat();
    const auto basic = tunesDecodes(layout, in, 5, false, ZoneTuning{0, true, 0.0f});
    const auto inPhase = tunesDecodes(layout, in, 5, false, ZoneTuning{2, true, 0.0f});
    double difference = 0.0;
    for (int c = 1; c < 5; ++c)
        for (int i = 0; i < frames; ++i)
            difference += std::abs(basic.getSample(c, i) - inPhase.getSample(c, i));
    EXPECT_GT(difference, 1.0);
}

// The layout's own values stand where Settings leaves them (no weight, the sub on, crossover 0).
TEST(SpeakerDecoder, AnUntunedZoneIsTheLayoutAsItIs)
{
    const auto layout = speakerfix::layoutFixture("booth-6.1");
    const auto in = knownBformat();
    expectSameSamples(tunesDecodes(layout, in, 9, false, ZoneTuning{}), coreDecodes(layout, in, 9), 7);
}

// What the OUTPUT page shows of a layout as it is: whether it has a sub (the Subwoofer box can act) and its
// own crossover (Crossover's value at "the layout's own").
TEST(SpeakerDecoder, ALayoutsOwnSubAndCrossoverAreRead)
{
    const auto facts = SpeakerDecoder::readFacts(speakerfix::layoutFixture("default-4.1"));
    ASSERT_TRUE(facts.has_value());
    EXPECT_TRUE(facts->hasSub);
    EXPECT_FLOAT_EQ(facts->crossoverHz, 150.0f);

    const juce::TemporaryFile temp;
    const auto withoutSub = temp.getFile();
    speakerfix::copyLayout("default-4.1", withoutSub);
    const auto file = withoutSub.getChildFile("main.parameters.json");
    auto parameters = juce::JSON::parse(file);
    parameters.getDynamicObject()->setProperty("swMode", 0);
    parameters.getDynamicObject()->setProperty("lowPassFrequency", 80.0);
    ASSERT_TRUE(file.replaceWithText(juce::JSON::toString(parameters)));
    const auto none = SpeakerDecoder::readFacts(withoutSub);
    ASSERT_TRUE(none.has_value());
    EXPECT_FALSE(none->hasSub);
    EXPECT_FLOAT_EQ(none->crossoverHz, 80.0f);
    withoutSub.deleteRecursively();

    EXPECT_FALSE(SpeakerDecoder::readFacts(withoutSub).has_value()) << "gone: nothing to read";
    const auto booth = SpeakerDecoder::readBoothFacts(speakerfix::layoutFixture("booth-6.1"));
    ASSERT_TRUE(booth.has_value());
    EXPECT_TRUE(booth->hasSub);
}

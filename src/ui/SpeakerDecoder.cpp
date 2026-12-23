// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "SpeakerDecoder.h"

#include "SpeakerLayouts.h"

#include <SpatialLaw.h>

#include <cmath>
#include <stdexcept>

namespace
{
const juce::String mainZone = "main", boothZone = "booth";
// Where a stem rests by default (spatial::Pose): the front, level, 60 degrees wide.
const a3::StereoPose frontPose{0.0f, 0.0f, 0.0f, spatial::Pose{}.width};
} // namespace

std::unique_ptr<SpeakerDecoder> SpeakerDecoder::load(const juce::File& directory, juce::String& error,
                                                     const ZoneTuning& tuning)
{
    return load(directory, mainZone, mainZone, tuning, error);
}

std::unique_ptr<SpeakerDecoder> SpeakerDecoder::loadBooth(const juce::File& directory, juce::String& error,
                                                          const ZoneTuning& tuning)
{
    return load(directory, boothZoneIn(directory), boothZone, tuning, error);
}

namespace
{
std::optional<SpeakerDecoder::Facts> factsOf(const juce::File& directory, const juce::String& zoneFiles)
{
    juce::String error;
    const auto read = a3::loadZone(directory, zoneFiles, error);
    if (!read)
        return std::nullopt;
    return SpeakerDecoder::Facts{read->layout.hasSub(), (float)read->parameters.getProperty("lowPassFrequency", 0.0)};
}
} // namespace

std::optional<SpeakerDecoder::Facts> SpeakerDecoder::readFacts(const juce::File& directory)
{
    return factsOf(directory, mainZone);
}

std::optional<SpeakerDecoder::Facts> SpeakerDecoder::readBoothFacts(const juce::File& directory)
{
    return factsOf(directory, boothZoneIn(directory));
}

namespace
{
// IEM's names in a decoder file's "Weights", by SimpleDecoder's choice index.
const char* const iemWeightNames[] = {"none", "maxrE", "inPhase"};

// SimpleDecoder takes its weights from the decoder file when it loads it (loadConfigFromString sets the
// "weights" parameter from "Weights", after the parameters were set): a weight is changed there.
juce::String withWeights(const juce::String& decoderJson, int weights)
{
    auto parsed = juce::JSON::parse(decoderJson);
    auto* decoder = parsed["Decoder"].getDynamicObject();
    if (decoder == nullptr || !juce::isPositiveAndBelow(weights, 3))
        return decoderJson;
    decoder->setProperty("Weights", iemWeightNames[weights]);
    return juce::JSON::toString(parsed);
}

// The design with Settings' edits of its parameters; the layout read again when the sub goes, since the
// sub's port comes from swMode (a3::parseLayout). Nothing changes for the default tuning.
std::optional<a3::ZoneDesign> tuned(a3::ZoneDesign design, const ZoneTuning& tuning, const juce::String& zoneFiles,
                                    juce::String& error)
{
    const bool dropSub = !tuning.sub && design.layout.hasSub();
    if (!tuning.weights && !dropSub && tuning.crossoverHz <= 0.0f && tuning.order == ambisonic::highestOrder)
        return design;
    auto parameters = design.parameters.clone();
    auto* values = parameters.getDynamicObject();
    if (values == nullptr)
        return design;
    values->setProperty("inputOrderSetting", a3::iemOrderSetting(tuning.order));
    if (tuning.weights)
        values->setProperty("weights", *tuning.weights);
    if (dropSub)
        values->setProperty("swMode", 0);
    if (tuning.crossoverHz > 0.0f)
    {
        values->setProperty("lowPassFrequency", tuning.crossoverHz);
        values->setProperty("highPassFrequency", tuning.crossoverHz);
    }
    const auto decoderJson = tuning.weights ? withWeights(design.layout.decoderJson, *tuning.weights) : design.layout.decoderJson;
    juce::String why;
    auto layout = a3::parseLayout(decoderJson, parameters, why);
    if (!layout)
    {
        error = zoneFiles + ".decoder.json: " + why;
        return std::nullopt;
    }
    return a3::ZoneDesign{std::move(*layout), parameters};
}

std::unique_ptr<a3::IemNode> frontEncoder(int order, juce::String& error)
{
    auto encoder = a3::IemNode::create(a3::IemKind::stereoEncoder, 2, SpeakerDecoder::busChannels);
    if (encoder == nullptr)
    {
        error = "IEM refused the StereoEncoder for the front";
        return nullptr;
    }
    if (const auto set = encoder->setParameter("orderSetting", a3::iemOrderSetting(order)); set.failed())
    {
        error = set.getErrorMessage();
        return nullptr;
    }
    return encoder;
}

void prepareFront(a3::IemNode& encoder, double sampleRate, int blockSize)
{
    // Before prepare: IEM's warm-up block settles the encoder's smoothing on the pose.
    encoder.setStereoPose(frontPose);
    encoder.prepare(sampleRate, blockSize);
}

// How much louder over the tops a mono signal is at the front than as W alone, as an amplitude. It depends on the
// layout, the weights and the order, so it is asked of the decoder: without its sub (and so without filters), one
// frame with W alone and one with the front encoder's channels. The square root of the powers' ratio.
float frontOverOmni(const a3::ZoneDesign& design, const juce::String& zoneFiles, int order, juce::String& error)
{
    constexpr double probeRate = 44100.0;
    constexpr int probeBlock = 8192; // longer than the 0.1 s IEM's overall gain glides after prepare
    constexpr int omniFrame = probeBlock - 2, frontFrame = probeBlock - 1;
    auto encoder = frontEncoder(order, error);
    if (encoder == nullptr)
        return 1.0f;
    prepareFront(*encoder, probeRate, probeBlock);
    juce::AudioBuffer<float> pair(SpeakerDecoder::busChannels, probeBlock);
    pair.clear();
    for (int side = 0; side < 2; ++side)
        juce::FloatVectorOperations::fill(pair.getWritePointer(side), 1.0f, probeBlock);
    encoder->process(pair);

    ZoneTuning topsOnly;
    topsOnly.sub = false;
    topsOnly.order = order;
    const auto tops = tuned(design, topsOnly, zoneFiles, error);
    if (!tops)
        return 1.0f;
    a3::ZoneDecoder zone(*tops, zoneFiles);
    zone.prepare(probeRate, probeBlock);
    juce::AudioBuffer<float> bus(SpeakerDecoder::busChannels, probeBlock);
    bus.clear();
    bus.setSample(0, omniFrame, 2.0f); // W of left = right = 1
    for (int c = 0; c < SpeakerDecoder::busChannels; ++c)
        bus.setSample(c, frontFrame, pair.getSample(c, probeBlock - 1));
    zone.process(bus, probeBlock);
    double omni = 0.0, atFront = 0.0;
    for (int p = 0; p < zone.ports(); ++p)
    {
        const auto* port = zone.port(p);
        omni += (double)port[omniFrame] * port[omniFrame];
        atFront += (double)port[frontFrame] * port[frontFrame];
    }
    return omni > 0.0 && atFront > 0.0 ? (float)std::sqrt(atFront / omni) : 1.0f;
}
} // namespace

std::unique_ptr<SpeakerDecoder> SpeakerDecoder::load(const juce::File& directory, const juce::String& zoneFiles,
                                                     const juce::String& portZone, const ZoneTuning& tuning,
                                                     juce::String& error)
{
    if (!ambisonic::offered(tuning.order))
    {
        error = "there is no ambisonic order " + juce::String(tuning.order) + " here";
        return nullptr;
    }
    error.clear();
    const auto read = a3::loadZone(directory, zoneFiles, error);
    if (!read)
        return nullptr;
    const auto design = tuned(*read, tuning, zoneFiles, error);
    if (!design)
        return nullptr;
    std::unique_ptr<SpeakerDecoder> decoder(new SpeakerDecoder());
    try
    {
        decoder->zone = std::make_unique<a3::ZoneDecoder>(*design, zoneFiles);
        if (tuning.staticPan == StaticPan::front)
            decoder->front = frontEncoder(tuning.order, error);
        else
            decoder->levelMatch = frontOverOmni(*design, zoneFiles, tuning.order, error);
    }
    catch (const std::runtime_error& refused)
    {
        error = refused.what();
        return nullptr;
    }
    if (error.isNotEmpty())
        return nullptr;
    decoder->pan = tuning.staticPan;
    decoder->decodedOrder = tuning.order;
    for (const auto& channel : a3::zoneChannels(design->layout))
        decoder->names.add(channel.name);
    for (const auto& port : a3::zonePortNames(portZone.toStdString(), design->layout))
        decoder->ports.add(port);
    decoder->where = directory;
    decoder->zoneRead = zoneFiles;
    return decoder;
}

SpeakerDecoder::~SpeakerDecoder() = default;

juce::StringArray SpeakerDecoder::outputNames() const
{
    return names;
}

void SpeakerDecoder::prepare(double sampleRate, int newBlockSize)
{
    if (newBlockSize <= 0 || !(sampleRate > 0.0))
        return;
    zone->prepare(sampleRate, newBlockSize);
    if (front != nullptr)
        prepareFront(*front, sampleRate, newBlockSize);
    busBuffer.setSize(busChannels, newBlockSize);
    busBuffer.clear();
    blockSize = newBlockSize;
}

void SpeakerDecoder::encodeStatic(const float* left, const float* right, int count)
{
    using Vector = juce::FloatVectorOperations;
    if (front == nullptr)
    {
        const auto gain = spatial::trim * levelMatch;
        auto* w = busBuffer.getWritePointer(0);
        Vector::copyWithMultiply(w, left, gain, count);
        Vector::addWithMultiply(w, right, gain, count);
        const bool sides = pan == StaticPan::sides;
        if (sides)
        {
            auto* y = busBuffer.getWritePointer(1);
            Vector::copyWithMultiply(y, left, gain, count);
            Vector::addWithMultiply(y, right, -gain, count);
        }
        for (int c = sides ? 2 : 1; c < busChannels; ++c)
            Vector::clear(busBuffer.getWritePointer(c), count);
        return;
    }
    juce::FloatVectorOperations::copy(busBuffer.getWritePointer(0), left, count);
    juce::FloatVectorOperations::copy(busBuffer.getWritePointer(1), right, count);
    juce::AudioBuffer<float> chunk(busBuffer.getArrayOfWritePointers(), busChannels, count);
    front->process(chunk);
    for (int c = 0; c < channelsRead(); ++c)
        juce::FloatVectorOperations::multiply(busBuffer.getWritePointer(c), spatial::trim, count);
}

void SpeakerDecoder::decode(int count)
{
    zone->process(busBuffer, count);
}

void SpeakerDecoder::writeTo(juce::AudioBuffer<float>& out, int startSample, int count) const
{
    const auto ports = std::min(outputs(), out.getNumChannels());
    zone->emit(out.getArrayOfWritePointers(), ports, startSample, count);
    for (int c = ports; c < out.getNumChannels(); ++c)
        juce::FloatVectorOperations::clear(out.getWritePointer(c, startSample), count);
}

void SpeakerDecoder::writePortsTo(juce::AudioBuffer<float>& out, int firstChannel, int startSample, int count) const
{
    if (firstChannel < 0)
        return;
    const auto fitting = std::min(outputs(), out.getNumChannels() - firstChannel);
    for (int port = 0; port < fitting; ++port)
        zone->copyPort(port, out.getWritePointer(firstChannel + port), startSample, count);
}

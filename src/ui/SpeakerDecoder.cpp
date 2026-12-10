// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "SpeakerDecoder.h"

#include "SpeakerLayouts.h"

#include <SpatialLaw.h>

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
    if (!tuning.weights && !dropSub && tuning.crossoverHz <= 0.0f)
        return design;
    auto parameters = design.parameters.clone();
    auto* values = parameters.getDynamicObject();
    if (values == nullptr)
        return design;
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
} // namespace

std::unique_ptr<SpeakerDecoder> SpeakerDecoder::load(const juce::File& directory, const juce::String& zoneFiles,
                                                     const juce::String& portZone, const ZoneTuning& tuning,
                                                     juce::String& error)
{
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
    }
    catch (const std::runtime_error& refused)
    {
        error = refused.what();
        return nullptr;
    }
    decoder->front = a3::IemNode::create(a3::IemKind::stereoEncoder, 2, busChannels);
    if (decoder->front == nullptr)
    {
        error = "IEM refused the StereoEncoder for the front";
        return nullptr;
    }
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
    // Before prepare: IEM's warm-up block settles the encoder's smoothing on the pose.
    front->setStereoPose(frontPose);
    front->prepare(sampleRate, newBlockSize);
    busBuffer.setSize(busChannels, newBlockSize);
    busBuffer.clear();
    blockSize = newBlockSize;
}

void SpeakerDecoder::encodeFront(const float* left, const float* right, int count)
{
    juce::FloatVectorOperations::copy(busBuffer.getWritePointer(0), left, count);
    juce::FloatVectorOperations::copy(busBuffer.getWritePointer(1), right, count);
    juce::AudioBuffer<float> chunk(busBuffer.getArrayOfWritePointers(), busChannels, count);
    front->process(chunk);
    for (int c = 0; c < busChannels; ++c)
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

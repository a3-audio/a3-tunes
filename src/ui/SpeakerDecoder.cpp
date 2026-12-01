// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "SpeakerDecoder.h"

#include <SpatialLaw.h>

#include <stdexcept>

namespace
{
const juce::String playedZone = "main";
// Where a stem rests by default (spatial::Pose): the front, level, 60 degrees wide.
const a3::StereoPose frontPose{0.0f, 0.0f, 0.0f, spatial::Pose{}.width};
} // namespace

std::unique_ptr<SpeakerDecoder> SpeakerDecoder::load(const juce::File& directory, juce::String& error)
{
    const auto design = a3::loadZone(directory, playedZone, error);
    if (!design)
        return nullptr;
    std::unique_ptr<SpeakerDecoder> decoder(new SpeakerDecoder());
    try
    {
        decoder->zone = std::make_unique<a3::ZoneDecoder>(*design, playedZone);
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
    for (const auto& port : a3::zonePortNames(playedZone.toStdString(), design->layout))
        decoder->ports.add(port);
    decoder->where = directory;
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

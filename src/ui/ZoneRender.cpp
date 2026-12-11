// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "ZoneRender.h"

#include <juce_events/juce_events.h>

#include <algorithm>

ZoneRender::ZoneRender(juce::AudioSource& source) : engine(source) {}

void ZoneRender::setPorts(std::vector<int> channels)
{
    mapped = std::move(channels);
}

std::vector<int> ZoneRender::channelsOf(OutputZone zone, int count)
{
    std::vector<int> channels;
    for (int port = 0; port < count; ++port)
        channels.push_back(port < zonelayout::width(zone) ? zonelayout::first(zone) + port : silent);
    return channels;
}

void ZoneRender::prepareToPlay(int blockSize, double sampleRate)
{
    if (!juce::MessageManager::existsAndIsCurrentThread())
        return;
    if (blockSize <= 0 || !(sampleRate > 0.0) || (blockSize == block && sampleRate == rate))
        return;
    ready.store(false);
    engine.prepareToPlay(blockSize, sampleRate);
    if (rendered.getNumChannels() != zonelayout::channels)
        rendered.setSize(zonelayout::channels, maxFrames);
    block = blockSize;
    rate = sampleRate;
    ready.store(true);
}

void ZoneRender::getNextAudioBlock(const juce::AudioSourceChannelInfo& info)
{
    info.clearActiveBufferRegion();
    if (!ready.load() || info.numSamples <= 0)
        return;
    const int ports = std::min(info.buffer->getNumChannels(), (int)mapped.size());
    for (int offset = 0; offset < info.numSamples; offset += maxFrames)
    {
        const int frames = std::min(maxFrames, info.numSamples - offset);
        juce::AudioSourceChannelInfo all(&rendered, 0, frames);
        all.clearActiveBufferRegion();
        engine.getNextAudioBlock(all);
        for (int p = 0; p < ports; ++p)
            if (const int channel = mapped[(size_t)p]; channel >= 0 && channel < rendered.getNumChannels())
                info.buffer->copyFrom(p, info.startSample + offset, rendered, channel, 0, frames);
    }
}

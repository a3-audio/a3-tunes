// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "ZoneFanout.h"

#include <juce_events/juce_events.h>

#include <algorithm>

class ZoneFanout::Tap : public juce::AudioSource
{
public:
    Tap(ZoneFanout& owner, OutputZone zone) : owner(owner), zone(zone) {}

    void prepareToPlay(int blockSize, double sampleRate) override
    {
        if (juce::MessageManager::existsAndIsCurrentThread())
            owner.prepare(blockSize, sampleRate);
    }
    void releaseResources() override {}
    void getNextAudioBlock(const juce::AudioSourceChannelInfo& info) override { owner.pull(zone, info); }

private:
    ZoneFanout& owner;
    const OutputZone zone;
};

ZoneFanout::ZoneFanout(juce::AudioSource& source, std::function<double()> nowMs) : engine(source), clock(std::move(nowMs))
{
    for (auto zone : {OutputZone::main, OutputZone::booth, OutputZone::phones})
        taps[(size_t)zone] = std::make_unique<Tap>(*this, zone);
}

juce::AudioSource& ZoneFanout::tap(OutputZone zone)
{
    return *taps[(size_t)zone];
}

ZoneFanout::~ZoneFanout() = default;

double ZoneFanout::now() const
{
    return clock ? clock() : juce::Time::getMillisecondCounterHiRes();
}

// The taps stop rendering first (they play silence meanwhile), then the lock waits for one that is in a
// render: the engine is never prepared under an audio thread.
void ZoneFanout::prepare(int blockSize, double sampleRate)
{
    if (blockSize <= 0 || !(sampleRate > 0.0) || (blockSize == block && sampleRate == rate))
        return;
    ready.store(false);
    const juce::SpinLock::ScopedLockType hold(lock);
    engine.prepareToPlay(blockSize, sampleRate);
    if (rendered.getNumChannels() != zonelayout::channels)
        rendered.setSize(zonelayout::channels, maxFrames);
    taken = 0b111;
    block = blockSize;
    rate = sampleRate;
    ready.store(true);
}

void ZoneFanout::renderIfNewCycle(OutputZone zone, int frames)
{
    const auto mark = 1u << (unsigned)zone;
    const auto at = now();
    const double halfBlockMs = 500.0 * frames / rate;
    if ((taken & mark) != 0 || at - renderedAtMs > halfBlockMs)
    {
        juce::AudioSourceChannelInfo all(&rendered, 0, frames);
        all.clearActiveBufferRegion();
        engine.getNextAudioBlock(all);
        taken = 0;
        renderedAtMs = at;
    }
    taken |= mark;
}

void ZoneFanout::pull(OutputZone zone, const juce::AudioSourceChannelInfo& info)
{
    info.clearActiveBufferRegion();
    if (!ready.load() || info.numSamples <= 0)
        return;
    const juce::SpinLock::ScopedLockType hold(lock);
    if (!ready.load())
        return;
    const int first = zonelayout::first(zone);
    const int ports = std::min(info.buffer->getNumChannels(), zonelayout::width(zone));
    for (int offset = 0; offset < info.numSamples; offset += maxFrames)
    {
        const int frames = std::min(maxFrames, info.numSamples - offset);
        renderIfNewCycle(zone, frames);
        for (int p = 0; p < ports; ++p)
            info.buffer->copyFrom(p, info.startSample + offset, rendered, first + p, 0, frames);
    }
}

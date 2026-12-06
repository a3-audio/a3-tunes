// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "DeckEngine.h"

#include "SpeakerDecoder.h"

#include <algorithm>

namespace
{
constexpr int bformatAt = 0;
constexpr int phonesAt = 25;

// The phones carry each deck's main mix through its own binaural decoder: LEVEL full, CUE<->MIX at
// MIX, as the 3D preview did; deck 3D is full, the decoder runs while the phones are the output.
void hearOnThePhones(DeckSpatial::Controls& settings, bool phones)
{
    settings.phonesDecoderOn.store(phones);
    settings.phonesLevel.store(1.0f);
    settings.phonesMix.store(1.0f);
    settings.deckThreeD.store(1.0f);
}

juce::File temporaryCacheFolder()
{
    return juce::File::getSpecialLocation(juce::File::tempDirectory).getNonexistentChildFile("a3tunes-decks", "");
}
} // namespace

DeckEngine::DeckEngine(const juce::File& analysisCacheFile)
    : ownCacheFolder(analysisCacheFile == juce::File() ? temporaryCacheFolder() : juce::File()),
      cache(analysisCacheFile == juce::File() ? ownCacheFolder.getChildFile("analysis.xml") : analysisCacheFile)
{
    formats.registerBasicFormats();
    for (size_t d = 0; d < hosts.size(); ++d)
    {
        hosts[d] = std::make_unique<DeckHost>(formats, pool, cache, tunesLayout());
        threeDOn[d].store(true);
        stemsLoaded[d].store(false);
        if (const auto error = hosts[d]->createSpatial(); error.isNotEmpty() && problem.isEmpty())
            problem = error;
        hearOnThePhones(hosts[d]->spatialPorts().settings(), true);
    }
    setEnvelopeHeld(true);
}

DeckEngine::~DeckEngine()
{
    pool.removeAllJobs(true, 5000);
    for (auto& host : hosts)
        host.reset();
    if (ownCacheFolder != juce::File())
        ownCacheFolder.deleteRecursively();
}

juce::String DeckEngine::load(int index, const StemSet& set)
{
    auto& host = deck(index);
    if (auto error = host.load(set); error.isNotEmpty())
        return error;
    stemsLoaded[(size_t)index].store(set.a3mkv && !set.a3mkvOriginal);
    return {};
}

void DeckEngine::setEnvelopeHeld(bool hold)
{
    held = hold;
    for (auto& host : hosts)
        host->spatialPorts().setEnvelopeHeld(hold);
}

void DeckEngine::setSpeakers(std::shared_ptr<SpeakerDecoder> decoder)
{
    if (decoder != nullptr && blockSize > 0)
        decoder->prepare(sampleRate, blockSize);
    for (auto& host : hosts)
        hearOnThePhones(host->spatialPorts().settings(), decoder == nullptr);
    releaseRetired();
    retired.push_back(std::atomic_load(&speakers));
    std::atomic_store(&speakers, std::move(decoder));
}

int DeckEngine::speakerOutputs() const
{
    const auto decoder = std::atomic_load(&speakers);
    return decoder != nullptr ? decoder->outputs() : 0;
}

void DeckEngine::releaseRetired()
{
    retired.erase(std::remove_if(retired.begin(), retired.end(), [](const auto& old) { return old.use_count() <= 1; }),
                  retired.end());
    for (auto& host : hosts)
        host->player().releaseRetired();
}

void DeckEngine::prepareToPlay(int samplesPerBlockExpected, double newSampleRate)
{
    if (samplesPerBlockExpected <= 0 || !(newSampleRate > 0.0))
        return;
    blockSize = 0;
    sampleRate = newSampleRate;
    for (size_t d = 0; d < hosts.size(); ++d)
    {
        hosts[d]->prepare(newSampleRate, samplesPerBlockExpected);
        spatial[d].setSize(tunesLayout().channels, samplesPerBlockExpected);
        plain[d].setSize(2, samplesPerBlockExpected);
        weight[d].setSize(1, samplesPerBlockExpected);
        threeDWeight[d].reset(newSampleRate, crossfadeSeconds);
        threeDWeight[d].setCurrentAndTargetValue(threeD((int)d) && threeDApplies((int)d) ? 1.0f : 0.0f);
    }
    mix.setSize(2, samplesPerBlockExpected);
    if (const auto decoder = std::atomic_load(&speakers))
        decoder->prepare(newSampleRate, samplesPerBlockExpected);
    blockSize = samplesPerBlockExpected;
}

void DeckEngine::releaseResources()
{
    for (auto& host : hosts)
        host->releaseResources();
}

void DeckEngine::getNextAudioBlock(const juce::AudioSourceChannelInfo& info)
{
    info.clearActiveBufferRegion();
    if (blockSize <= 0 || info.numSamples <= 0)
        return;
    for (int offset = 0; offset < info.numSamples; offset += blockSize)
        renderChunk(*info.buffer, info.startSample + offset, std::min(blockSize, info.numSamples - offset));
}

void DeckEngine::renderChunk(juce::AudioBuffer<float>& out, int startSample, int count)
{
    for (int d = 0; d < decks; ++d)
    {
        const auto& stemPairs = hosts[(size_t)d]->render(spatial[(size_t)d], 0, count);
        sumPlain(d, stemPairs, count);
        fillWeights(d, count);
    }
    if (const auto decoder = std::atomic_load(&speakers))
        return mixSpeakers(*decoder, out, startSample, count);
    mixPhones(out, startSample, count);
}

// The deck's stems after their knob and mute, as one stereo pair.
void DeckEngine::sumPlain(int d, const juce::AudioBuffer<float>& stemPairs, int count)
{
    auto& pair = plain[(size_t)d];
    pair.clear(0, count);
    for (int stem = 0; stem < StemDeckPlayer::numStems; ++stem)
        for (int side = 0; side < 2; ++side)
            pair.addFrom(side, 0, stemPairs, 2 * stem + side, 0, count);
}

void DeckEngine::fillWeights(int d, int count)
{
    auto& smoothed = threeDWeight[(size_t)d];
    smoothed.setTargetValue(threeD(d) && threeDApplies(d) ? 1.0f : 0.0f);
    auto* w = weight[(size_t)d].getWritePointer(0);
    for (int i = 0; i < count; ++i)
        w[i] = smoothed.getNextValue();
}

// Each deck's plain sum and its binaural pair, crossfaded by its 3D weight, onto out's first pair.
void DeckEngine::mixPhones(juce::AudioBuffer<float>& out, int startSample, int count)
{
    const auto sides = std::min(2, out.getNumChannels());
    for (int side = 0; side < sides; ++side)
    {
        auto* target = out.getWritePointer(side, startSample);
        for (int d = 0; d < decks; ++d)
        {
            const auto* dry = plain[(size_t)d].getReadPointer(side);
            const auto* binaural = spatial[(size_t)d].getReadPointer(phonesAt + side);
            const auto* w = weight[(size_t)d].getReadPointer(0);
            for (int i = 0; i < count; ++i)
                target[i] += dry[i] + (binaural[i] - dry[i]) * w[i];
        }
    }
}

// The front encoding is linear: the decks' weighted plain sums are encoded once (replacing the
// bus), then each deck's weighted B-format is added; the zone decodes the sum onto out.
void DeckEngine::mixSpeakers(SpeakerDecoder& decoder, juce::AudioBuffer<float>& out, int startSample, int count)
{
    mix.clear(0, count);
    for (int d = 0; d < decks; ++d)
    {
        const auto* w = weight[(size_t)d].getReadPointer(0);
        for (int side = 0; side < 2; ++side)
        {
            auto* target = mix.getWritePointer(side);
            const auto* dry = plain[(size_t)d].getReadPointer(side);
            for (int i = 0; i < count; ++i)
                target[i] += dry[i] * (1.0f - w[i]);
        }
    }
    decoder.encodeFront(mix.getReadPointer(0), mix.getReadPointer(1), count);
    auto& bus = decoder.bus();
    for (int d = 0; d < decks; ++d)
    {
        const auto* w = weight[(size_t)d].getReadPointer(0);
        for (int c = 0; c < SpeakerDecoder::busChannels; ++c)
        {
            auto* target = bus.getWritePointer(c);
            const auto* deckBus = spatial[(size_t)d].getReadPointer(bformatAt + c);
            for (int i = 0; i < count; ++i)
                target[i] += deckBus[i] * w[i];
        }
    }
    decoder.decode(count);
    decoder.writeTo(out, startSample, count);
}

EventPublisher::Sinks sinksFor(DeckMotion& motion)
{
    EventPublisher::Sinks sinks;
    sinks.shots = [&motion](const std::vector<stemevents::Event>& events) { motion.setEvents(events); };
    sinks.positions = [&motion](const a3tadapter::PositionTable& table) { motion.setPositions(table); };
    sinks.widths = [&motion](const a3tadapter::WidthTable& table) { motion.setWidths(table); };
    return sinks;
}

namespace
{
void asTheDecksTrack(DeckHost& host, const std::function<void()>& publish)
{
    auto& motion = host.spatialPorts().motion();
    motion.newTrack();
    publish();
    motion.trackReady((std::uint32_t)host.player().handovers());
}
} // namespace

std::unique_ptr<EventPublisher> publisherFor(DeckHost& host, EventDocument& document)
{
    std::unique_ptr<EventPublisher> publisher;
    asTheDecksTrack(host, [&] {
        publisher = std::make_unique<EventPublisher>(document, sinksFor(host.spatialPorts().motion()));
    });
    return publisher;
}

void republishInto(DeckHost& host, EventPublisher& publisher)
{
    asTheDecksTrack(host, [&publisher] { publisher.publish(); });
}

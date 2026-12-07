// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "DeckEngine.h"

#include "SpeakerDecoder.h"

#include <algorithm>

namespace
{
constexpr int bformatAt = 0;
constexpr int phonesAt = 25;
static_assert(SpeakerDecoder::busChannels == Mixer::bformatChannels, "the desk's deck strip is the decoder's bus");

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
    mixBus.setSize(SpeakerDecoder::busChannels, samplesPerBlockExpected);
    mainPair.setSize(2, samplesPerBlockExpected);
    boothPair.setSize(2, samplesPerBlockExpected);
    desk.prepare(newSampleRate, samplesPerBlockExpected);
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
    applyStemControls();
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

// The desk's stem faders and mutes are the players' stem gain and mute: before the spatial encoder,
// so each acts on its stem alone (and the mute after the encoder, ruling R5, as the deck has it).
void DeckEngine::applyStemControls()
{
    for (int d = 0; d < decks; ++d)
        for (int stem = 0; stem < Mixer::stems; ++stem)
        {
            auto& player = hosts[(size_t)d]->player();
            player.setStemGain(stem, desk.stemGain(d, stem));
            player.setStemMuted(stem, desk.stemMute(d, stem).load(std::memory_order_relaxed));
        }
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

// Each deck's plain sum and its binaural pair, crossfaded by its 3D weight (in place, in plain), is
// the deck's pair; the desk's channels take them to Main on out's first pair and Booth on its second.
void DeckEngine::mixPhones(juce::AudioBuffer<float>& out, int startSample, int count)
{
    std::array<const float* const*, decks> pairs{};
    for (int d = 0; d < decks; ++d)
    {
        const auto* w = weight[(size_t)d].getReadPointer(0);
        for (int side = 0; side < 2; ++side)
        {
            auto* pair = plain[(size_t)d].getWritePointer(side);
            const auto* binaural = spatial[(size_t)d].getReadPointer(phonesAt + side);
            for (int i = 0; i < count; ++i)
                pair[i] += (binaural[i] - pair[i]) * w[i];
        }
        pairs[(size_t)d] = plain[(size_t)d].getArrayOfReadPointers();
    }
    const bool booth = out.getNumChannels() >= 4;
    desk.mixPairs(pairs, mainPair.getArrayOfWritePointers(), booth ? boothPair.getArrayOfWritePointers() : nullptr, count);
    for (int side = 0; side < std::min(2, out.getNumChannels()); ++side)
        out.copyFrom(side, startSample, mainPair, side, 0, count);
    if (booth)
        for (int side = 0; side < 2; ++side)
            out.copyFrom(2 + side, startSample, boothPair, side, 0, count);
}

// Each deck's B-format at its 3D weight and its plain pair at the rest (both in place) through the
// desk's channels: the plain sum is encoded at the front (replacing the decoder's bus; the encoding is
// linear), the B-format sum added, and the zone decodes it onto out.
void DeckEngine::mixSpeakers(SpeakerDecoder& decoder, juce::AudioBuffer<float>& out, int startSample, int count)
{
    std::array<const float* const*, decks> bformat{}, pairs{};
    for (int d = 0; d < decks; ++d)
    {
        const auto* w = weight[(size_t)d].getReadPointer(0);
        for (int side = 0; side < 2; ++side)
        {
            auto* dry = plain[(size_t)d].getWritePointer(side);
            for (int i = 0; i < count; ++i)
                dry[i] *= 1.0f - w[i];
        }
        for (int c = 0; c < SpeakerDecoder::busChannels; ++c)
            juce::FloatVectorOperations::multiply(spatial[(size_t)d].getWritePointer(bformatAt + c), w, count);
        bformat[(size_t)d] = spatial[(size_t)d].getArrayOfReadPointers() + bformatAt;
        pairs[(size_t)d] = plain[(size_t)d].getArrayOfReadPointers();
    }
    desk.mixSpatial(bformat, pairs, mixBus.getArrayOfWritePointers(), mix.getArrayOfWritePointers(), count);
    decoder.encodeFront(mix.getReadPointer(0), mix.getReadPointer(1), count);
    auto& bus = decoder.bus();
    for (int c = 0; c < SpeakerDecoder::busChannels; ++c)
        bus.addFrom(c, 0, mixBus, c, 0, count);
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

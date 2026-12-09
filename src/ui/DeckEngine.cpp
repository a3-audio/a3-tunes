// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "DeckEngine.h"

#include "SpeakerDecoder.h"

#include <algorithm>

namespace
{
constexpr int bformatAt = 0;
constexpr int phonesAt = 25;
constexpr int maxBoothPorts = 31; // a zone's most outputs (a3::parseLayout)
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

// A decoder that already plays the Booth (only its channel moves) is not prepared again: the audio
// thread is using it.
void DeckEngine::setBooth(std::shared_ptr<SpeakerDecoder> decoder, int firstChannel)
{
    const auto playing = std::atomic_load(&booth);
    const bool alreadyPlaying = playing != nullptr && decoder != nullptr && playing->decoder == decoder;
    if (decoder != nullptr && blockSize > 0 && !alreadyPlaying)
        decoder->prepare(sampleRate, blockSize);
    boothDecodeCount.store(0);
    releaseRetired();
    retiredBooths.push_back(std::atomic_load(&booth));
    std::atomic_store(&booth, std::make_shared<BoothRoute>(BoothRoute{std::move(decoder), firstChannel}));
}

int DeckEngine::boothOutputs() const
{
    const auto route = std::atomic_load(&booth);
    return route != nullptr && route->decoder != nullptr ? route->decoder->outputs() : 0;
}

void DeckEngine::releaseRetired()
{
    retired.erase(std::remove_if(retired.begin(), retired.end(), [](const auto& old) { return old.use_count() <= 1; }),
                  retired.end());
    retiredBooths.erase(std::remove_if(retiredBooths.begin(), retiredBooths.end(),
                                       [](const auto& old) { return old.use_count() <= 1; }),
                        retiredBooths.end());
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
        dry[d].setSize(2, samplesPerBlockExpected);
        weight[d].setSize(1, samplesPerBlockExpected);
        threeDWeight[d].reset(newSampleRate, crossfadeSeconds);
        threeDWeight[d].setCurrentAndTargetValue(threeD((int)d) && threeDApplies((int)d) ? 1.0f : 0.0f);
    }
    mix.setSize(2, samplesPerBlockExpected);
    mixBus.setSize(SpeakerDecoder::busChannels, samplesPerBlockExpected);
    mainPair.setSize(2, samplesPerBlockExpected);
    boothPair.setSize(2, samplesPerBlockExpected);
    boothBus.setSize(SpeakerDecoder::busChannels, samplesPerBlockExpected);
    boothPlain.setSize(2, samplesPerBlockExpected);
    desk.prepare(newSampleRate, samplesPerBlockExpected);
    if (const auto decoder = std::atomic_load(&speakers))
        decoder->prepare(newSampleRate, samplesPerBlockExpected);
    if (const auto route = std::atomic_load(&booth); route != nullptr && route->decoder != nullptr)
        route->decoder->prepare(newSampleRate, samplesPerBlockExpected);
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
    const auto route = std::atomic_load(&booth);
    if (const auto decoder = std::atomic_load(&speakers))
        return mixSpeakers(*decoder, route.get(), out, startSample, count);
    mixPhones(route.get(), out, startSample, count);
}

// The Booth's decoder runs this block: there is one, and BOOTH does not stand at 0.
bool DeckEngine::boothDecodes(const BoothRoute* route) const
{
    return route != nullptr && route->decoder != nullptr && route->firstChannel >= 0 && !desk.boothSilent();
}

// Each deck's plain pair at the rest of its 3D weight: what its B-format does not carry.
void DeckEngine::splitDry(int count)
{
    for (int d = 0; d < decks; ++d)
    {
        const auto* w = weight[(size_t)d].getReadPointer(0);
        for (int side = 0; side < 2; ++side)
        {
            const auto* from = plain[(size_t)d].getReadPointer(side);
            auto* to = dry[(size_t)d].getWritePointer(side);
            for (int i = 0; i < count; ++i)
                to[i] = from[i] * (1.0f - w[i]);
        }
    }
}

// Each deck's B-format at its 3D weight, in place.
void DeckEngine::weighBformat(int count)
{
    for (int d = 0; d < decks; ++d)
    {
        const auto* w = weight[(size_t)d].getReadPointer(0);
        for (int c = 0; c < SpeakerDecoder::busChannels; ++c)
            juce::FloatVectorOperations::multiply(spatial[(size_t)d].getWritePointer(bformatAt + c), w, count);
    }
}

// The Booth's sums before MAIN (boothBus, boothPlain) through its own decoder, as Main's are through
// the speakers': the plain pair encoded at the front, the B-format added; then its ports onto out from
// its first channel, BOOTH behind the decoder (Core's EngineZone), metered there.
void DeckEngine::decodeBooth(const BoothRoute& route, juce::AudioBuffer<float>& out, int startSample, int count)
{
    auto& decoder = *route.decoder;
    decoder.encodeFront(boothPlain.getReadPointer(0), boothPlain.getReadPointer(1), count);
    auto& bus = decoder.bus();
    for (int c = 0; c < SpeakerDecoder::busChannels; ++c)
        bus.addFrom(c, 0, boothBus, c, 0, count);
    decoder.decode(count);
    decoder.writePortsTo(out, route.firstChannel, startSample, count);
    std::array<float*, maxBoothPorts> ports{};
    const auto fitting = juce::jlimit(0, maxBoothPorts, std::min(decoder.outputs(), out.getNumChannels() - route.firstChannel));
    for (int p = 0; p < fitting; ++p)
        ports[(size_t)p] = out.getWritePointer(route.firstChannel + p, startSample);
    desk.boothStage(ports.data(), fitting, count);
    boothDecodeCount.fetch_add(1, std::memory_order_relaxed);
}

// The lanes' stem pots, mutes and solos are the players' stem gain and mute (a solo mutes the deck's
// other stems, with the mute's own glide): before the spatial encoder, so each acts on its stem alone
// (and the mute after the encoder, ruling R5, as the deck has it).
void DeckEngine::applyStemControls()
{
    for (int d = 0; d < decks; ++d)
        for (int stem = 0; stem < Mixer::stems; ++stem)
        {
            auto& player = hosts[(size_t)d]->player();
            player.setStemGain(stem, desk.stemGain(d, stem));
            player.setStemMuted(stem, desk.stemSilenced(d, stem));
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
// the deck's pair; the desk's channels take them to Main on out's first pair. The Booth: with its own
// decoder the decks' B-format and dry pairs through the desk's Booth sums and its decoder; without one,
// Main's sum as a pair from its first channel, where out has two channels there.
void DeckEngine::mixPhones(const BoothRoute* route, juce::AudioBuffer<float>& out, int startSample, int count)
{
    const bool decoded = boothDecodes(route);
    if (decoded)
    {
        splitDry(count);
        weighBformat(count);
    }
    std::array<const float* const*, decks> pairs{}, bformat{}, drys{};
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
        bformat[(size_t)d] = spatial[(size_t)d].getArrayOfReadPointers() + bformatAt;
        drys[(size_t)d] = dry[(size_t)d].getArrayOfReadPointers();
    }
    const bool sum = !decoded && route != nullptr && route->decoder == nullptr && route->firstChannel >= 0
                     && out.getNumChannels() >= route->firstChannel + 2;
    if (decoded)
        desk.mixPairsWithBooth(pairs, mainPair.getArrayOfWritePointers(), bformat, drys,
                               {boothBus.getArrayOfWritePointers(), boothPlain.getArrayOfWritePointers()}, count);
    else
        desk.mixPairs(pairs, mainPair.getArrayOfWritePointers(), sum ? boothPair.getArrayOfWritePointers() : nullptr, count);
    for (int side = 0; side < std::min(2, out.getNumChannels()); ++side)
        out.copyFrom(side, startSample, mainPair, side, 0, count);
    if (sum)
        for (int side = 0; side < 2; ++side)
            out.copyFrom(route->firstChannel + side, startSample, boothPair, side, 0, count);
    if (decoded)
        decodeBooth(*route, out, startSample, count);
}

// Each deck's B-format at its 3D weight and its plain pair at the rest through the desk's channels: the
// plain sum is encoded at the front (replacing the decoder's bus; the encoding is linear), the B-format
// sum added, and the zone decodes it onto out. The Booth's own decoder, when it has one, decodes the
// same sums taken before MAIN onto its channels.
void DeckEngine::mixSpeakers(SpeakerDecoder& decoder, const BoothRoute* route, juce::AudioBuffer<float>& out,
                             int startSample, int count)
{
    splitDry(count);
    weighBformat(count);
    std::array<const float* const*, decks> bformat{}, pairs{};
    for (int d = 0; d < decks; ++d)
    {
        bformat[(size_t)d] = spatial[(size_t)d].getArrayOfReadPointers() + bformatAt;
        pairs[(size_t)d] = dry[(size_t)d].getArrayOfReadPointers();
    }
    const bool decoded = boothDecodes(route);
    const Mixer::BoothBus boothSums{boothBus.getArrayOfWritePointers(), boothPlain.getArrayOfWritePointers()};
    desk.mixSpatial(bformat, pairs, mixBus.getArrayOfWritePointers(), mix.getArrayOfWritePointers(), count,
                    decoded ? &boothSums : nullptr);
    decoder.encodeFront(mix.getReadPointer(0), mix.getReadPointer(1), count);
    auto& bus = decoder.bus();
    for (int c = 0; c < SpeakerDecoder::busChannels; ++c)
        bus.addFrom(c, 0, mixBus, c, 0, count);
    decoder.decode(count);
    decoder.writeTo(out, startSample, count);
    if (decoded)
        decodeBooth(*route, out, startSample, count);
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

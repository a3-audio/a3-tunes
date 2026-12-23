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

Mixer::Output meterOf(OutputZone zone)
{
    return zone == OutputZone::booth ? Mixer::Output::booth : Mixer::Output::main;
}

// The phones carry each deck's main mix through its own binaural decoder: LEVEL full, CUE<->MIX at
// MIX, as the 3D preview did; deck 3D is full. The phones always play, so the decoder always runs.
void hearOnThePhones(DeckSpatial::Controls& settings)
{
    settings.phonesDecoderOn.store(true);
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
        hearOnThePhones(hosts[d]->spatialPorts().settings());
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

juce::String DeckEngine::switchSet(int index, const StemSet& set)
{
    return deck(index).switchTo(set);
}

// A switch the deck's player took in this block: 3D applies to stems, not to an original, from here on (the
// weight's own 10 ms crossfade follows), not from when it was asked for while the new set still decoded.
void DeckEngine::followSwitch(int d)
{
    const auto& player = hosts[(size_t)d]->player();
    const auto taken = player.switches();
    if (taken == switchesSeen[(size_t)d])
        return;
    switchesSeen[(size_t)d] = taken;
    stemsLoaded[(size_t)d].store(!player.playsA3mkvOriginal());
}

void DeckEngine::setEnvelopeHeld(bool hold)
{
    held = hold;
    for (auto& host : hosts)
        host->spatialPorts().setEnvelopeHeld(hold);
}

void DeckEngine::setZone(OutputZone zone, std::shared_ptr<SpeakerDecoder> decoder)
{
    if (zone == OutputZone::phones)
        return;
    if (decoder != nullptr && blockSize > 0)
        decoder->prepare(sampleRate, blockSize);
    decodeCounts[zone == OutputZone::booth ? 1 : 0].store(0);
    releaseRetired();
    retired.push_back(std::atomic_load(&zoneSlot(zone)));
    std::atomic_store(&zoneSlot(zone), std::move(decoder));
}

void DeckEngine::setOrders(int bus, int phones)
{
    for (auto& host : hosts)
        if (auto* spatialEngine = host->spatialPorts().deckSpatial())
        {
            spatialEngine->setOrder(bus);
            spatialEngine->setPhonesOrder(phones);
        }
    desk.setBusChannels(ambisonic::channelsOf(bus));
    busOrder.store(bus);
}

int DeckEngine::zoneOutputs(OutputZone zone) const
{
    if (zone == OutputZone::phones)
        return zonelayout::phonesWidth;
    const auto decoder = std::atomic_load(&zoneSlot(zone));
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
        dry[d].setSize(2, samplesPerBlockExpected);
        weight[d].setSize(1, samplesPerBlockExpected);
        threeDWeight[d].reset(newSampleRate, crossfadeSeconds);
        threeDWeight[d].setCurrentAndTargetValue(threeD((int)d) && threeDApplies((int)d) ? 1.0f : 0.0f);
    }
    phonesPair.setSize(2, samplesPerBlockExpected);
    zoneBus.setSize(SpeakerDecoder::busChannels, samplesPerBlockExpected);
    zonePlain.setSize(2, samplesPerBlockExpected);
    desk.prepare(newSampleRate, samplesPerBlockExpected);
    phonesEq.prepare(newSampleRate, samplesPerBlockExpected);
    for (auto zone : {OutputZone::main, OutputZone::booth})
        if (const auto decoder = std::atomic_load(&zoneSlot(zone)))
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

// The decks, then the desk's three outputs: the phones' pair and the zones' sums before MAIN, which MAIN's
// and BOOTH's decoders read.
void DeckEngine::renderChunk(juce::AudioBuffer<float>& out, int startSample, int count)
{
    applyStemControls();
    for (int d = 0; d < decks; ++d)
    {
        const auto& stemPairs = hosts[(size_t)d]->render(spatial[(size_t)d], 0, count);
        followSwitch(d);
        sumPlain(d, stemPairs, count);
        fillWeights(d, count);
    }
    splitDry(count);
    weighBformat(count);
    crossfadeBinaural(count);
    std::array<const float* const*, decks> pairs{}, bformat{}, drys{};
    for (int d = 0; d < decks; ++d)
    {
        pairs[(size_t)d] = plain[(size_t)d].getArrayOfReadPointers();
        bformat[(size_t)d] = spatial[(size_t)d].getArrayOfReadPointers() + bformatAt;
        drys[(size_t)d] = dry[(size_t)d].getArrayOfReadPointers();
    }
    desk.mixOutputs(pairs, phonesPair.getArrayOfWritePointers(), bformat, drys,
                    {zoneBus.getArrayOfWritePointers(), zonePlain.getArrayOfWritePointers()}, count);
    writePhones(out, startSample, count);
    decodeZone(OutputZone::main, out, startSample, count);
    decodeZone(OutputZone::booth, out, startSample, count);
}

// Each deck's plain sum and its binaural pair, crossfaded by its 3D weight, in place in plain: the deck's
// phones pair. After splitDry, which reads the plain sum.
void DeckEngine::crossfadeBinaural(int count)
{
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
    }
}

// The headphone curve on the phones' pair, then the pair onto its place in out (when out has it).
void DeckEngine::writePhones(juce::AudioBuffer<float>& out, int startSample, int count)
{
    phonesEq.process(phonesPair.getArrayOfWritePointers(), count);
    // A buffer narrower than the zones' layout (a stereo caller) gets the phones on its first two channels.
    const int first = out.getNumChannels() >= zonelayout::channels ? zonelayout::first(OutputZone::phones) : 0;
    for (int side = 0; side < 2 && first + side < out.getNumChannels(); ++side)
        out.copyFrom(first + side, startSample, phonesPair, side, 0, count);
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
    const auto carried = ambisonic::channelsOf(busOrder.load(std::memory_order_relaxed));
    for (int d = 0; d < decks; ++d)
    {
        const auto* w = weight[(size_t)d].getReadPointer(0);
        for (int c = 0; c < carried; ++c)
            juce::FloatVectorOperations::multiply(spatial[(size_t)d].getWritePointer(bformatAt + c), w, count);
    }
}

// The zones' sums before MAIN (zoneBus, zonePlain) through the zone's decoder, as a3-core's zone decodes
// its bus: the dry pair by its static pan, the B-format added; then its ports onto out at the zone's
// place, MAIN or BOOTH behind the decoder (Core's EngineZone), metered there. No decoder, or its level at
// rest at 0: the zone is silent and its meter falls.
void DeckEngine::decodeZone(OutputZone zone, juce::AudioBuffer<float>& out, int startSample, int count)
{
    const auto decoder = std::atomic_load(&zoneSlot(zone));
    // A stereo caller (narrower than the zones' layout) hears the phones only.
    if (decoder == nullptr || desk.zoneSilent(meterOf(zone)) || out.getNumChannels() < zonelayout::channels)
        return desk.meterSilence(meterOf(zone), count);
    decoder->encodeStatic(zonePlain.getReadPointer(0), zonePlain.getReadPointer(1), count);
    auto& bus = decoder->bus();
    for (int c = 0; c < decoder->channelsRead(); ++c)
        bus.addFrom(c, 0, zoneBus, c, 0, count);
    decoder->decode(count);
    const int first = zonelayout::first(zone);
    decoder->writePortsTo(out, first, startSample, count);
    std::array<float*, zonelayout::zoneWidth> ports{};
    const auto fitting = juce::jlimit(0, zonelayout::zoneWidth, std::min(decoder->outputs(), out.getNumChannels() - first));
    for (int p = 0; p < fitting; ++p)
        ports[(size_t)p] = out.getWritePointer(first + p, startSample);
    desk.zoneStage(meterOf(zone), ports.data(), fitting, count);
    decodeCounts[zone == OutputZone::booth ? 1 : 0].fetch_add(1, std::memory_order_relaxed);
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

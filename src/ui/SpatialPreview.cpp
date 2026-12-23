// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "SpatialPreview.h"

#include "SpeakerDecoder.h"

#include <DeckSpatial.h>
#include <PositionEvents.h>

#include <algorithm>
#include <cmath>

namespace
{
constexpr double crossfadeSeconds = 0.01;
} // namespace

SpatialPreview::SpatialPreview() = default;
SpatialPreview::~SpatialPreview() = default;

std::unique_ptr<SpatialPreview> SpatialPreview::create(juce::String& error)
{
    std::unique_ptr<SpatialPreview> preview(new SpatialPreview());
    preview->engine = DeckSpatial::create(error);
    if (preview->engine == nullptr)
        return nullptr;

    // The deck's phones bus as the one output: the main mix through its binaural decoder (LEVEL
    // full, CUE<->MIX at MIX), nothing cued, no aux. Deck 3D is full; each stem's envelope is the
    // shot engine's (DECK) or held at 1 (FULL), set every block.
    auto& controls = preview->engine->controls();
    controls.phonesDecoderOn.store(true);
    controls.phonesLevel.store(1.0f);
    controls.phonesMix.store(1.0f);
    controls.deckThreeD.store(1.0f);
    controls.playing.store(true);
    for (int s = 0; s < stems; ++s)
    {
        controls.envelope[(size_t)s].store(1.0f);
        const auto home = spatial::Pose{};
        preview->heardAzimuth[(size_t)s].store(home.azimuth);
        preview->heardElevation[(size_t)s].store(home.elevation);
        preview->heardWidth[(size_t)s].store(home.width);
    }
    return preview;
}

void SpatialPreview::setShots(const std::vector<stemevents::Event>& events)
{
    shots.setEvents(events);
}

void SpatialPreview::setPositions(const a3tadapter::PositionTable& table)
{
    shots.setPositions(table);
}

void SpatialPreview::setWidths(const a3tadapter::WidthTable& table)
{
    shots.setWidths(table);
}

EventPublisher::Sinks SpatialPreview::sinks()
{
    EventPublisher::Sinks sinks;
    sinks.shots = [this](const std::vector<stemevents::Event>& events) { setShots(events); };
    sinks.positions = [this](const a3tadapter::PositionTable& table) { setPositions(table); };
    sinks.widths = [this](const a3tadapter::WidthTable& table) { setWidths(table); };
    return sinks;
}

void SpatialPreview::setGrid(std::optional<CachedGrid::Entry> entry)
{
    auto& slot = grid.writeSlot();
    slot.valid = entry.has_value() && entry->bpm > 0.0 && std::isfinite(entry->bpm) && std::isfinite(entry->firstBeat);
    slot.bpm = slot.valid ? entry->bpm : 0.0;
    slot.firstBeat = slot.valid ? entry->firstBeat : 0.0;
    grid.commit();
}

// DeckMotion's order: its banks emptied and its generation counted first, then the clock's track
// moves, so no block runs the new track on the old lists.
void SpatialPreview::newTrack()
{
    shots.newTrack();
    track.fetch_add(1);
}

void SpatialPreview::trackReady()
{
    shots.trackReady(track.load());
}

void SpatialPreview::prepare(double newSampleRate, int newBlockSize)
{
    if (newBlockSize <= 0 || !(newSampleRate > 0.0))
        return;
    if (!engine->prepare(newSampleRate, newBlockSize))
        return;
    sampleRate = newSampleRate;
    stemInput.setSize(2 * stems, newBlockSize);
    phones.setSize(2, newBlockSize);
    deckBus.setSize(SpeakerDecoder::busChannels, newBlockSize);
    fade.setSize(1, newBlockSize);
    if (const auto decoder = std::atomic_load(&speakers))
        decoder->prepare(newSampleRate, newBlockSize);
    weight.reset(newSampleRate, crossfadeSeconds);
    weight.setCurrentAndTargetValue(0.0f);
    shots.dropPendingPresses();
    blockSize = newBlockSize;
    isPrepared.store(true);
}

// The deck's clock from Tunes' playhead: the beat as StripModel's secondsToBeat counts it (from the
// grid's first beat), the grid's tempo, rate 1 (Tunes plays at the file's speed), no loop.
motionlite::Clock SpatialPreview::clockAt(Playhead playhead, bool playing)
{
    motionlite::Clock clock;
    const auto& now = grid.acquire();
    if (now.valid)
    {
        clock.beat = ((double)playhead.frame / sampleRate - now.firstBeat) * now.bpm / 60.0;
        clock.bpm = now.bpm;
    }
    clock.playing = playing;
    clock.seeks = playhead.seeks;
    clock.track = track.load(std::memory_order_acquire);
    return clock;
}

void SpatialPreview::advanceShots(Playhead playhead, int numSamples, bool playing)
{
    auto& controls = engine->controls();
    shots.advance(clockAt(playhead, playing), (double)numSamples / sampleRate, homes, controls);
    const bool full = modeNow.load(std::memory_order_relaxed) == Mode::full;
    for (size_t s = 0; s < (size_t)stems; ++s)
    {
        if (full)
            controls.envelope[s].store(1.0f, std::memory_order_relaxed);
        heardAzimuth[s].store(controls.azimuth[s].load(std::memory_order_relaxed), std::memory_order_relaxed);
        heardElevation[s].store(controls.elevation[s].load(std::memory_order_relaxed), std::memory_order_relaxed);
        heardWidth[s].store(controls.width[s].load(std::memory_order_relaxed), std::memory_order_relaxed);
    }
}

void SpatialPreview::setSpeakers(std::shared_ptr<SpeakerDecoder> decoder)
{
    if (decoder != nullptr && blockSize > 0)
        decoder->prepare(sampleRate, blockSize);
    releaseRetired();
    retired.push_back(std::atomic_load(&speakers));
    // Speakers or phones, not both: renderSpeakers asks the engine for no phones output, so its
    // binaural decoder rests (DeckSpatial runs it only for a phones pair) and primes again on the way back.
    std::atomic_store(&speakers, std::move(decoder));
}

int SpatialPreview::speakerOutputs() const
{
    const auto decoder = std::atomic_load(&speakers);
    return decoder != nullptr ? decoder->outputs() : 0;
}

void SpatialPreview::releaseRetired()
{
    retired.erase(std::remove_if(retired.begin(), retired.end(), [](const auto& old) { return old.use_count() <= 1; }),
                  retired.end());
}

// The stems of [offset, offset + count) into the engine's inputs, gain applied; where a stem has no
// more audio, silence. Then the engine, into `outputs`.
void SpatialPreview::runDeck(const Stems& in, int offset, int count, const DeckSpatial::Outputs& outputs)
{
    for (int s = 0; s < stems; ++s)
    {
        const auto& stem = in[(size_t)s];
        const auto have = stem.left == nullptr ? 0 : juce::jlimit(0, count, stem.frames - offset);
        for (int side = 0; side < 2; ++side)
        {
            auto* target = stemInput.getWritePointer(2 * s + side);
            const auto* source = side == 0 ? stem.left : stem.right;
            if (have > 0)
                juce::FloatVectorOperations::copyWithMultiply(target, source + offset, stem.gain, have);
            if (have < count)
                juce::FloatVectorOperations::clear(target + have, count - have);
        }
    }

    engine->process(stemInput.getArrayOfReadPointers(), outputs, count);
}

// The engine's phones bus into `phones`.
void SpatialPreview::renderChunk(const Stems& in, int offset, int count)
{
    DeckSpatial::Outputs outputs;
    outputs.phones = {phones.getWritePointer(0), phones.getWritePointer(1)};
    runDeck(in, offset, count, outputs);
}

// Per chunk: the plain sum in out's channels 0 and 1 at the front (while the 3D weight is below 1),
// the deck's main B-format (while it is above 0), the bus between them by the weight, then the
// layout's decode onto out's channels.
void SpatialPreview::renderSpeakers(SpeakerDecoder& decoder, const Stems& in, Playhead playhead,
                                    juce::AudioBuffer<float>& out, int startSample, int numSamples)
{
    for (int offset = 0; offset < numSamples; offset += blockSize)
    {
        const auto count = std::min(blockSize, numSamples - offset);
        advanceShots({playhead.frame + offset, playhead.seeks}, count, true);
        const auto at = startSample + offset;
        const bool settled = !weight.isSmoothing();
        const bool deckOnly = settled && weight.getCurrentValue() == 1.0f;
        const bool frontOnly = settled && weight.getCurrentValue() == 0.0f;
        auto& bus = decoder.bus();
        if (!deckOnly)
            decoder.encodeStatic(out.getReadPointer(0, at), out.getReadPointer(1, at), count);
        if (!frontOnly)
        {
            DeckSpatial::Outputs outputs;
            for (int c = 0; c < SpeakerDecoder::busChannels; ++c)
                outputs.bformat[(size_t)c] = (deckOnly ? bus : deckBus).getWritePointer(c);
            runDeck(in, offset, count, outputs);
        }
        if (!deckOnly && !frontOnly)
        {
            auto* w = fade.getWritePointer(0);
            for (int i = 0; i < count; ++i)
                w[i] = weight.getNextValue();
            for (int c = 0; c < SpeakerDecoder::busChannels; ++c)
            {
                auto* mixed = bus.getWritePointer(c);
                const auto* deck = deckBus.getReadPointer(c);
                for (int i = 0; i < count; ++i)
                    mixed[i] += (deck[i] - mixed[i]) * w[i];
            }
        }
        decoder.decode(count);
        decoder.writeTo(out, at, count);
    }
}

void SpatialPreview::stand(Playhead playhead, int numSamples)
{
    if (blockSize <= 0 || numSamples <= 0)
        return;
    advanceShots(playhead, numSamples, false);
}

void SpatialPreview::render(const Stems& in, Playhead playhead, bool wanted, juce::AudioBuffer<float>& out,
                            int startSample, int numSamples)
{
    if (blockSize <= 0 || numSamples <= 0 || out.getNumChannels() < 2)
        return;
    weight.setTargetValue(wanted ? 1.0f : 0.0f);
    if (const auto decoder = std::atomic_load(&speakers))
        return renderSpeakers(*decoder, in, playhead, out, startSample, numSamples);
    if (!weight.isSmoothing() && weight.getCurrentValue() == 0.0f)
    {
        advanceShots(playhead, numSamples, true); // off: the plain sum stays, the engine rests
        return;
    }

    for (int offset = 0; offset < numSamples; offset += blockSize)
    {
        const auto count = std::min(blockSize, numSamples - offset);
        advanceShots({playhead.frame + offset, playhead.seeks}, count, true);
        renderChunk(in, offset, count);
        auto* left = out.getWritePointer(0, startSample + offset);
        auto* right = out.getWritePointer(1, startSample + offset);
        const auto* binauralLeft = phones.getReadPointer(0);
        const auto* binauralRight = phones.getReadPointer(1);
        if (!weight.isSmoothing() && weight.getCurrentValue() == 1.0f)
        {
            juce::FloatVectorOperations::copy(left, binauralLeft, count);
            juce::FloatVectorOperations::copy(right, binauralRight, count);
            continue;
        }
        for (int i = 0; i < count; ++i)
        {
            const auto w = weight.getNextValue();
            left[i] = left[i] * (1.0f - w) + binauralLeft[i] * w;
            right[i] = right[i] * (1.0f - w) + binauralRight[i] * w;
        }
    }
}

spatial::Pose SpatialPreview::poseHeard(int stem) const
{
    if (stem < 0 || stem >= stems)
        return {};
    const auto i = (size_t)stem;
    return {heardAzimuth[i].load(std::memory_order_relaxed), heardElevation[i].load(std::memory_order_relaxed),
            heardWidth[i].load(std::memory_order_relaxed)};
}

float SpatialPreview::movingGainNow(int stem) const
{
    return engine->movingGainNow(stem);
}

SpatialPreview::Timing SpatialPreview::timing() const
{
    const auto parts = engine->timing();
    return {parts.encoders, parts.bed, parts.phonesDecoder};
}

void SpatialPreview::resetTiming()
{
    engine->resetTiming();
}

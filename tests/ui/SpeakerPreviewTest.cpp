// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
// The 3D preview on speakers (Plan 15.4b): DeckSpatial's main B-format through a layout's main zone
// (SpeakerDecoder) onto the output's first channels; the original and 3D off as the stereo sum
// encoded at the front through the same decoder. Offline: the test calls the engine's block itself,
// as the JACK callback would, on an 8-channel output.
#include "ui/PlaybackEngine.h"
#include "ui/SpatialPreview.h"
#include "ui/SpeakerDecoder.h"
#include "ui/ZoneRender.h"
#include "AllocationCounter.h"
#include "SpeakerFixtures.h"

#include <EventDocument.h>
#include <EventPublisher.h>
#include <a3-links/PortRenderer.h>

#include <gtest/gtest.h>

#include <memory>
#include <vector>

namespace
{
constexpr int rate = 44100;
constexpr int blockSize = 256;
constexpr int deviceChannels = 8;
constexpr int blocksPerSecond = rate / blockSize;

std::shared_ptr<const TrackAudio> noiseTrack(juce::int64 frames, int seed, bool decorrelated)
{
    auto audio = std::make_shared<TrackAudio>();
    audio->frames = frames;
    for (int side = 0; side < 2; ++side)
    {
        juce::Random random(side == 1 && decorrelated ? seed + 1000 : seed);
        std::vector<float> samples((size_t)frames);
        for (auto& s : samples)
            s = 0.25f * (2.0f * random.nextFloat() - 1.0f);
        audio->channels.push_back(std::move(samples));
    }
    return audio;
}

a3t::Event setpos(int stem, double azimuth, std::vector<a3t::PathPoint> path = {})
{
    a3t::Event e;
    e.type = a3t::EventType::setpos;
    e.stem = stem;
    e.beat = 0.0;
    e.azimuth = azimuth;
    e.path = std::move(path);
    return e;
}

using Channels = std::vector<std::vector<float>>;

std::shared_ptr<SpeakerDecoder> loadLayout(const juce::String& fixture)
{
    juce::String error;
    std::shared_ptr<SpeakerDecoder> decoder = SpeakerDecoder::load(speakerfix::layoutFixture(fixture), error);
    EXPECT_NE(decoder, nullptr) << error;
    return decoder;
}

double energy(const std::vector<float>& s)
{
    double sum = 0.0;
    for (auto x : s)
        sum += (double)x * x;
    return sum;
}

struct SpeakerPreview : ::testing::Test
{
    std::unique_ptr<SpatialPreview> preview;
    PlaybackEngine engine;
    juce::AudioBuffer<float> buffer{deviceChannels, blockSize};

    void SetUp() override
    {
        juce::String error;
        preview = SpatialPreview::create(error);
        ASSERT_NE(preview, nullptr) << error;
        engine.attachPreview(preview.get());
        engine.prepareToPlay(blockSize, rate);
        CachedGrid::Entry grid;
        grid.bpm = 120.0;
        grid.firstBeat = 0.0;
        preview->setGrid(grid);
    }

    void play(std::vector<std::shared_ptr<const TrackAudio>> sources, SourceKind kind)
    {
        engine.setSources(std::move(sources), kind);
        engine.play();
    }

    Channels render(int blocks)
    {
        Channels out((size_t)deviceChannels);
        for (int b = 0; b < blocks; ++b)
        {
            buffer.clear();
            engine.getNextAudioBlock(juce::AudioSourceChannelInfo(&buffer, 0, blockSize));
            for (int c = 0; c < deviceChannels; ++c)
                out[(size_t)c].insert(out[(size_t)c].end(), buffer.getReadPointer(c), buffer.getReadPointer(c) + blockSize);
        }
        return out;
    }

    // What the speakers play for the plain stereo sum of `sources`: an engine without a preview makes
    // the sum, a fresh decoder of the same layout encodes it at the front and decodes it.
    static Channels frontSumThrough(const juce::String& layout, std::vector<std::shared_ptr<const TrackAudio>> sources,
                                    SourceKind kind, int blocks)
    {
        PlaybackEngine plain;
        plain.prepareToPlay(blockSize, rate);
        plain.setSources(std::move(sources), kind);
        plain.play();
        auto decoder = loadLayout(layout);
        decoder->prepare(rate, blockSize);
        juce::AudioBuffer<float> b(deviceChannels, blockSize);
        Channels out((size_t)deviceChannels);
        for (int i = 0; i < blocks; ++i)
        {
            b.clear();
            plain.getNextAudioBlock(juce::AudioSourceChannelInfo(&b, 0, blockSize));
            decoder->encodeStatic(b.getReadPointer(0), b.getReadPointer(1), blockSize);
            decoder->decode(blockSize);
            decoder->writeTo(b, 0, blockSize);
            for (int c = 0; c < deviceChannels; ++c)
                out[(size_t)c].insert(out[(size_t)c].end(), b.getReadPointer(c), b.getReadPointer(c) + blockSize);
        }
        return out;
    }
};
} // namespace

TEST_F(SpeakerPreview, TheOriginalOnSpeakersIsTheStereoSumAtTheFrontThroughTheLayout)
{
    const auto original = noiseTrack(2 * rate, 3, true);
    preview->setSpeakers(loadLayout("default-4.1"));
    play({original}, SourceKind::original);
    EXPECT_FALSE(engine.previewHeard()) << "the original is not the 3D preview";

    const auto heard = render(blocksPerSecond);
    const auto expected = frontSumThrough("default-4.1", {original}, SourceKind::original, blocksPerSecond);
    for (int c = 0; c < deviceChannels; ++c)
        EXPECT_EQ(heard[(size_t)c], expected[(size_t)c]) << "channel " << c + 1;
    for (int c = 0; c < 5; ++c)
        EXPECT_GT(energy(heard[(size_t)c]), 1e-3) << "output " << c + 1 << " of the 4.1 plays";
    for (int c = 5; c < deviceChannels; ++c)
        EXPECT_EQ(energy(heard[(size_t)c]), 0.0) << "channel " << c + 1 << " is past the layout";
}

TEST_F(SpeakerPreview, PreviewOffOnSpeakersIsTheStereoSumAtTheFrontToo)
{
    const juce::int64 frames = 2 * rate;
    std::vector<std::shared_ptr<const TrackAudio>> stems{noiseTrack(frames, 4, false), noiseTrack(frames, 5, true),
                                                         noiseTrack(frames, 6, false), noiseTrack(frames, 7, true)};
    EventDocument document({setpos(0, 90.0), setpos(1, -135.0)});
    EventPublisher publisher(document, preview->sinks());
    preview->setSpeakers(loadLayout("booth-6.1"));
    engine.setPreviewOn(false);
    play(stems, SourceKind::stems);

    const auto heard = render(blocksPerSecond);
    const auto expected = frontSumThrough("booth-6.1", stems, SourceKind::stems, blocksPerSecond);
    for (int c = 0; c < deviceChannels; ++c)
        EXPECT_EQ(heard[(size_t)c], expected[(size_t)c]) << "channel " << c + 1;
}

TEST_F(SpeakerPreview, StemsIn3DPlayOnEveryOutputAndThePhonesDecoderRests)
{
    const juce::int64 frames = 2 * rate;
    std::vector<std::shared_ptr<const TrackAudio>> stems{noiseTrack(frames, 8, false), noiseTrack(frames, 9, true),
                                                         noiseTrack(frames, 10, false), noiseTrack(frames, 11, true)};
    EventDocument document({setpos(0, 45.0), setpos(1, -45.0), setpos(2, 135.0), setpos(3, -135.0)});
    EventPublisher publisher(document, preview->sinks());
    preview->setSpeakers(loadLayout("default-4.1"));
    EXPECT_EQ(preview->speakerOutputs(), 5);
    play(stems, SourceKind::stems);
    ASSERT_TRUE(engine.previewHeard());
    render(8);
    preview->resetTiming();

    const auto heard = render(blocksPerSecond);
    const auto front = frontSumThrough("default-4.1", stems, SourceKind::stems, 8 + blocksPerSecond);
    for (int c = 0; c < 5; ++c)
        EXPECT_GT(energy(heard[(size_t)c]), 1e-3) << "output " << c + 1;
    for (int c = 5; c < deviceChannels; ++c)
        EXPECT_EQ(energy(heard[(size_t)c]), 0.0) << "channel " << c + 1;
    EXPECT_NE(heard[1], std::vector<float>(front[1].end() - (long)heard[1].size(), front[1].end()))
        << "3D places the stems, it is not the front sum";
    EXPECT_GT(preview->timing().encoders, 0.0) << "the deck's encoders ran";
    EXPECT_EQ(preview->timing().phonesDecoder, 0.0) << "speakers or phones, not both: the binaural decoder rests";
}

TEST_F(SpeakerPreview, BackToPhonesIsTheBinauralPairOnTwoChannels)
{
    const juce::int64 frames = 2 * rate;
    play({noiseTrack(frames, 12, false), noiseTrack(frames, 13, true)}, SourceKind::stems);
    EventDocument document({setpos(0, 90.0)});
    EventPublisher publisher(document, preview->sinks());
    preview->setSpeakers(loadLayout("default-4.1"));
    render(blocksPerSecond / 4);
    preview->setSpeakers(nullptr);
    EXPECT_EQ(preview->speakerOutputs(), 0);
    render(blocksPerSecond / 4); // the binaural decoder primes and fades in
    const auto heard = render(blocksPerSecond / 2);
    EXPECT_GT(energy(heard[0]), 1e-3);
    EXPECT_GT(energy(heard[1]), 1e-3);
    for (int c = 2; c < deviceChannels; ++c)
        EXPECT_EQ(energy(heard[(size_t)c]), 0.0) << "channel " << c + 1 << " is silent on phones";
    EXPECT_GT(preview->timing().phonesDecoder, 0.0) << "the binaural decoder runs again";
}

// The decoder is built and prepared where setSpeakers is called (the message thread), at the
// preview's block; a restart of the device prepares it again at the new block.
TEST_F(SpeakerPreview, TheDecoderIsPreparedWhereItIsHandedOverAndOnEveryPrepare)
{
    auto decoder = loadLayout("default-4.1");
    EXPECT_EQ(decoder->preparedBlockSize(), 0);
    preview->setSpeakers(decoder);
    EXPECT_EQ(decoder->preparedBlockSize(), blockSize);
    engine.prepareToPlay(512, rate);
    EXPECT_EQ(decoder->preparedBlockSize(), 512);
}

// The replaced decoder is never freed on the audio thread: the preview keeps it until the message
// thread's releaseRetired, after the audio has moved on.
TEST_F(SpeakerPreview, AReplacedDecoderIsFreedOnTheMessageThread)
{
    play({noiseTrack(rate, 14, true)}, SourceKind::original);
    auto first = loadLayout("default-4.1");
    std::weak_ptr<SpeakerDecoder> watch = first;
    preview->setSpeakers(std::move(first));
    render(2);
    preview->setSpeakers(loadLayout("booth-6.1"));
    render(2);
    EXPECT_FALSE(watch.expired()) << "kept until the message thread lets it go";
    preview->releaseRetired();
    EXPECT_TRUE(watch.expired());
    EXPECT_EQ(preview->speakerOutputs(), 7);
}

TEST_F(SpeakerPreview, NoAllocationOnTheSpeakerPath)
{
    const juce::int64 frames = 10 * rate;
    std::vector<std::shared_ptr<const TrackAudio>> stems{noiseTrack(frames, 15, false), noiseTrack(frames, 16, true),
                                                         noiseTrack(frames, 17, false), noiseTrack(frames, 18, true)};
    EventDocument document({setpos(0, 0.0, {{4.0, 170.0, 30.0}}), setpos(1, 90.0, {{2.0, -90.0, -20.0}}),
                            setpos(2, -120.0), setpos(3, 45.0, {{1.0, 60.0, 60.0}})});
    EventPublisher publisher(document, preview->sinks());
    preview->setSpeakers(loadLayout("default-4.1"));
    play(stems, SourceKind::stems);
    const juce::AudioSourceChannelInfo info(&buffer, 0, blockSize);
    for (int b = 0; b < 4; ++b) // the nodes' first blocks after prepare, outside the count
        engine.getNextAudioBlock(info);

    const auto countBlocks = [&](int blocks, const std::function<void(int)>& during) {
        const alloccount::Scope counting;
        for (int b = 0; b < blocks; ++b)
        {
            during(b);
            engine.getNextAudioBlock(info);
        }
    };
    // 3D on, crossfading off to the front sum and back.
    countBlocks(2 * blocksPerSecond, [&](int b) {
        if (b == blocksPerSecond / 2)
            engine.setPreviewOn(false);
        if (b == blocksPerSecond)
            engine.setPreviewOn(true);
    });
    EXPECT_EQ(alloccount::allocations.load(), 0);
    EXPECT_EQ(alloccount::deallocations.load(), 0);

    // Another layout, built and prepared here (the message thread), then played.
    preview->setSpeakers(loadLayout("booth-6.1"));
    countBlocks(blocksPerSecond, [](int) {});
    EXPECT_EQ(alloccount::allocations.load(), 0) << "after a layout change";
    EXPECT_EQ(alloccount::deallocations.load(), 0) << "the old decoder is not freed on the audio thread";

    // The original on speakers.
    engine.setSources({noiseTrack(frames, 19, true)}, SourceKind::original);
    countBlocks(blocksPerSecond, [](int) {});
    EXPECT_EQ(alloccount::allocations.load(), 0) << "the original through the front encoder";
    EXPECT_EQ(alloccount::deallocations.load(), 0);
    EXPECT_EQ(preview->speakerOutputs(), 7);
}

// The JACK client plays the engine through a3-library's PortRenderer (its process step) and a
// ZoneRender: no allocation there either, also for a block larger than the engine was prepared for
// (the server's block grew; the engine plays it in pieces).
TEST_F(SpeakerPreview, NoAllocationOnTheSpeakersOwnPorts)
{
    const juce::int64 frames = 10 * rate;
    std::vector<std::shared_ptr<const TrackAudio>> stems{noiseTrack(frames, 21, false), noiseTrack(frames, 22, true),
                                                         noiseTrack(frames, 23, false), noiseTrack(frames, 24, true)};
    EventDocument document({setpos(0, 0.0, {{4.0, 170.0, 30.0}}), setpos(1, 90.0), setpos(2, -120.0), setpos(3, 45.0)});
    EventPublisher publisher(document, preview->sinks());
    preview->setSpeakers(loadLayout("default-4.1"));
    play(stems, SourceKind::stems);

    constexpr int ports = 5, jackBlock = 4 * blockSize;
    ZoneRender source(engine);
    source.prepareToPlay(blockSize, rate);
    source.setPorts(ZoneRender::channelsOf(OutputZone::main, ports));
    a3::links::PortRenderer renderer;
    renderer.prepare(ports, jackBlock);
    Channels out((size_t)ports, std::vector<float>((size_t)jackBlock));
    std::vector<float*> destinations;
    for (auto& port : out)
        destinations.push_back(port.data());
    for (int b = 0; b < 4; ++b) // the nodes' first blocks after prepare, outside the count
        renderer.render(source, destinations.data(), blockSize);

    double heard = 0.0;
    {
        const alloccount::Scope counting;
        for (int b = 0; b < blocksPerSecond / 2; ++b)
        {
            renderer.render(source, destinations.data(), b % 2 == 0 ? blockSize : jackBlock);
            if (b == blocksPerSecond / 4)
                engine.setPreviewOn(false);
        }
    }
    EXPECT_EQ(alloccount::allocations.load(), 0);
    EXPECT_EQ(alloccount::deallocations.load(), 0);
    for (const auto& port : out)
        heard += energy(port);
    EXPECT_GT(heard, 0.0) << "the ports got the speakers' feeds";
}

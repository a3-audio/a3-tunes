// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "ui/PlaybackEngine.h"

#include <gtest/gtest.h>

#include <atomic>
#include <cstdlib>
#include <new>

// Counts the allocations of the thread that asks for it: the audio block must make none.
namespace
{
thread_local bool countingAllocations = false;
std::atomic<int> allocations{0};

void* counted(std::size_t size)
{
    if (countingAllocations)
        ++allocations;
    if (auto* p = std::malloc(size == 0 ? 1 : size))
        return p;
    throw std::bad_alloc();
}
} // namespace

void* operator new(std::size_t size) { return counted(size); }
void* operator new[](std::size_t size) { return counted(size); }
void operator delete(void* p) noexcept { std::free(p); }
void operator delete[](void* p) noexcept { std::free(p); }
void operator delete(void* p, std::size_t) noexcept { std::free(p); }
void operator delete[](void* p, std::size_t) noexcept { std::free(p); }

namespace
{
std::shared_ptr<const TrackAudio> constant(juce::int64 frames, std::vector<float> perChannel)
{
    auto audio = std::make_shared<TrackAudio>();
    audio->frames = frames;
    for (auto value : perChannel)
        audio->channels.emplace_back((size_t)frames, value);
    return audio;
}

// Sample i of every channel is i / 1e6: a frame can be read off its value.
std::shared_ptr<const TrackAudio> ramp(juce::int64 frames)
{
    auto audio = std::make_shared<TrackAudio>();
    audio->frames = frames;
    audio->channels.resize(2);
    for (auto& channel : audio->channels)
        for (juce::int64 i = 0; i < frames; ++i)
            channel.push_back((float)i / 1.0e6f);
    return audio;
}

struct Engine : ::testing::Test
{
    static constexpr int blockSize = 256;
    PlaybackEngine engine;
    juce::AudioBuffer<float> buffer{2, blockSize};

    Engine() { engine.prepareToPlay(blockSize, 44100.0); }

    void render(int samples = blockSize)
    {
        buffer.setSize(2, samples, false, false, true);
        buffer.applyGain(0.0f);
        buffer.setSample(0, 0, 99.0f); // what the engine must overwrite
        engine.getNextAudioBlock(juce::AudioSourceChannelInfo(&buffer, 0, samples));
    }
};
} // namespace

TEST_F(Engine, SumsFourSourcesWithGain)
{
    engine.setSources({constant(10000, {0.1f, 0.1f}), constant(10000, {0.2f, 0.2f}), constant(10000, {0.3f, 0.3f}),
                       constant(10000, {0.4f, -0.4f})});
    engine.setGain(1, 0.5f);
    engine.setGain(2, 0.0f);
    engine.setGain(3, 2.0f);
    engine.play();
    render();
    EXPECT_NEAR(buffer.getSample(0, 0), 0.1f + 0.1f + 0.0f + 0.8f, 1e-6f);
    EXPECT_NEAR(buffer.getSample(1, 100), 0.1f + 0.1f + 0.0f - 0.8f, 1e-6f);
}

TEST_F(Engine, SeekThenReadStartsAtTheFrame)
{
    engine.setSources({ramp(10000)});
    engine.seekFrames(1000);
    engine.play();
    render();
    EXPECT_FLOAT_EQ(buffer.getSample(0, 0), 1000.0f / 1.0e6f);
    EXPECT_FLOAT_EQ(buffer.getSample(1, 10), 1010.0f / 1.0e6f);
    EXPECT_EQ(engine.positionFrames(), 1000 + blockSize);
}

TEST_F(Engine, PausedGivesSilenceAndKeepsPosition)
{
    engine.setSources({ramp(10000)});
    engine.seekFrames(500);
    EXPECT_FALSE(engine.playing());
    render();
    EXPECT_EQ(buffer.getMagnitude(0, blockSize), 0.0f);
    EXPECT_EQ(engine.positionFrames(), 500);

    engine.play();
    render();
    engine.pause();
    render();
    EXPECT_EQ(buffer.getMagnitude(0, blockSize), 0.0f);
    EXPECT_EQ(engine.positionFrames(), 500 + blockSize);
}

TEST_F(Engine, StopsAtTheEndWithSilence)
{
    engine.setSources({constant(1000, {0.5f, 0.5f})});
    engine.seekFrames(990);
    engine.play();
    render(32);
    EXPECT_FLOAT_EQ(buffer.getSample(0, 9), 0.5f);
    EXPECT_EQ(buffer.getMagnitude(0, 10, 22), 0.0f);
    EXPECT_EQ(buffer.getMagnitude(1, 10, 22), 0.0f);
    EXPECT_FALSE(engine.playing());
    EXPECT_EQ(engine.positionFrames(), 1000);
    render(32);
    EXPECT_EQ(buffer.getMagnitude(0, 32), 0.0f);
}

TEST_F(Engine, MonoSourceGoesToBothChannels)
{
    engine.setSources({constant(1000, {0.25f})});
    engine.play();
    render();
    EXPECT_FLOAT_EQ(buffer.getSample(0, 5), 0.25f);
    EXPECT_FLOAT_EQ(buffer.getSample(1, 5), 0.25f);
}

TEST_F(Engine, SwapSourcesKeepsThePosition)
{
    engine.setSources({constant(10000, {0.1f, 0.1f}), constant(10000, {0.1f, 0.1f})});
    engine.seekFrames(4000);
    engine.play();
    render();
    const auto before = engine.positionFrames();

    engine.setSources({ramp(10000)}); // the Stem/Original switch: same length, other tracks
    EXPECT_EQ(engine.positionFrames(), before);
    EXPECT_TRUE(engine.playing());
    render();
    EXPECT_FLOAT_EQ(buffer.getSample(0, 0), (float)before / 1.0e6f);
}

TEST_F(Engine, AReplacedSetIsDroppedOnceReleased)
{
    auto stems = constant(1000, {0.1f, 0.1f});
    engine.setSources({stems});
    engine.setSources({constant(1000, {0.2f, 0.2f})});
    EXPECT_GT(stems.use_count(), 1) << "kept until the audio thread can no longer hold it";
    engine.releaseRetired();
    EXPECT_EQ(stems.use_count(), 1) << "the other mode's buffers are gone";
    EXPECT_EQ(engine.sourceCount(), 1);
}

TEST_F(Engine, SeekIsClampedToTheTrack)
{
    engine.setSources({constant(1000, {0.1f, 0.1f})});
    engine.seekFrames(-5);
    EXPECT_EQ(engine.positionFrames(), 0);
    engine.seekFrames(5000);
    EXPECT_EQ(engine.positionFrames(), 1000);
}

TEST_F(Engine, NoAllocationInTheBlock)
{
    engine.setSources({constant(100000, {0.1f, 0.1f}), constant(100000, {0.2f}), ramp(100000), ramp(100000)});
    engine.setGain(0, 0.7f);
    engine.play();
    buffer.setSize(2, blockSize);
    const juce::AudioSourceChannelInfo info(&buffer, 0, blockSize);

    allocations = 0;
    countingAllocations = true;
    for (int block = 0; block < 100; ++block)
        engine.getNextAudioBlock(info);
    countingAllocations = false;
    EXPECT_EQ(allocations.load(), 0);
    EXPECT_EQ(engine.positionFrames(), 100 * blockSize);
}

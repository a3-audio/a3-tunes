// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "ui/DeckTransport.h"
#include "AllocationCounter.h"
#include "MessagePump.h"
#include "TestAudio.h"
#include "TinyA3mkv.h"

#include <gtest/gtest.h>

// What PlaybackEngine's tests held, held now on a deck (a3-deck) through the transport: the stems
// summed with their gains, seeks, pause, the end, mono, clamping, no allocation. 3D off, so the
// output is the plain sum (DeckEngine).
namespace
{
using Sample = std::function<float(int channel, juce::int64 frame)>;

struct Transport : ::testing::Test
{
    static constexpr int blockSize = 256;
    tiny::TempDir temp;
    DeckEngine decks;
    DeckTransport transport{decks};
    juce::AudioBuffer<float> buffer{2, blockSize};
    int files = 0;
    // The player reports where it has read to, and its resampler reads a few frames ahead of what
    // is heard (3 at a ratio of 1, measured); PlaybackEngine read no further than it played.
    static constexpr double readAhead = 4.0;
    // A stopped deck leaves the desk's EQ ringing out (Core's channel does the same): far below anything
    // heard (-180 dBFS), not exactly 0 as the plain sum was before the desk.
    static constexpr float deskRingOut = 1e-9f;

    Transport()
    {
        decks.setThreeD(0, false);
        decks.setThreeD(1, false);
        decks.prepareToPlay(blockSize, 44100.0);
    }

    // A file of `frames` frames on a deck slot; WAV is mapped and read as written (24 bit).
    juce::File stem(juce::int64 frames, int channels, Sample sample, bool flac = false)
    {
        testaudio::Format format;
        format.flac = flac;
        format.channels = channels;
        const auto file = temp.dir.getChildFile("stem" + juce::String(++files) + (flac ? ".flac" : ".wav"));
        EXPECT_TRUE(testaudio::write(file, (double)frames / 44100.0, format, std::move(sample)));
        return file;
    }

    static Sample constant(float left, float right)
    {
        return [left, right](int channel, juce::int64) { return channel == 0 ? left : right; };
    }

    // Sample i of every channel is i / 1e6: a frame can be read off its value.
    static Sample ramp()
    {
        return [](int, juce::int64 i) { return (float)i / 1.0e6f; };
    }

    void load(std::vector<juce::File> stems)
    {
        StemSet set;
        set.name = "transport";
        for (size_t s = 0; s < stems.size(); ++s)
            set.files[s] = stems[s];
        ASSERT_EQ(decks.load(transport.selected(), set), juce::String());
        ASSERT_TRUE(uitest::pumpUntil([&] { return transport.deck().player().isReady(); }));
    }

    void render(int samples = blockSize)
    {
        buffer.setSize(2, samples, false, false, true);
        buffer.applyGain(0.0f);
        buffer.setSample(0, 0, 99.0f); // what the engine must overwrite
        decks.getNextAudioBlock(juce::AudioSourceChannelInfo(&buffer, 0, samples));
    }
};
} // namespace

TEST_F(Transport, SumsFourSourcesWithGain)
{
    load({stem(10000, 2, constant(0.1f, 0.1f)), stem(10000, 2, constant(0.2f, 0.2f)), stem(10000, 2, constant(0.3f, 0.3f)),
          stem(10000, 2, constant(0.4f, -0.4f))});
    // The desk's stem faders are the player's stem gains (Core's stage law: 0 dB at the top).
    auto& desk = decks.mixer();
    const auto deck = transport.selected();
    desk.stemFader(deck, 1).store(0.5f);
    desk.stemFader(deck, 2).store(0.0f);
    const auto half = desk.stemGain(deck, 1);
    transport.play();
    for (int b = 0; b < 8; ++b) // past the output's first blocks
        render();
    EXPECT_NEAR(buffer.getSample(0, 100), 0.1f + 0.2f * half + 0.0f + 0.4f, 1e-5f);
    EXPECT_NEAR(buffer.getSample(1, 100), 0.1f + 0.2f * half + 0.0f - 0.4f, 1e-5f);
    EXPECT_EQ(transport.sourceCount(), 4);
}

TEST_F(Transport, SeekThenReadStartsAtTheFrame)
{
    load({stem(10000, 2, ramp())});
    transport.seekFrames(1000);
    transport.play();
    render();
    EXPECT_NEAR(buffer.getSample(0, 0), 1000.0f / 1.0e6f, 1e-6f);
    EXPECT_NEAR(buffer.getSample(1, 10), 1010.0f / 1.0e6f, 1e-6f);
    EXPECT_NEAR((double)transport.positionFrames(), 1000 + blockSize, readAhead);
}

TEST_F(Transport, PausedGivesSilenceAndKeepsPosition)
{
    load({stem(10000, 2, ramp())});
    transport.seekFrames(500);
    EXPECT_FALSE(transport.playing());
    render();
    EXPECT_EQ(buffer.getMagnitude(0, blockSize), 0.0f);
    EXPECT_EQ(transport.positionFrames(), 500);

    transport.play();
    render();
    transport.pause();
    render();
    EXPECT_LT(buffer.getMagnitude(0, blockSize), deskRingOut);
    EXPECT_NEAR((double)transport.positionFrames(), 500 + blockSize, readAhead);
}

TEST_F(Transport, StopsAtTheEndWithSilence)
{
    load({stem(1000, 2, constant(0.5f, 0.5f))});
    transport.seekFrames(990);
    transport.play();
    render(32);
    EXPECT_NEAR(buffer.getSample(0, 9), 0.5f, 1e-6f);
    EXPECT_LT(buffer.getMagnitude(0, 10, 22), deskRingOut);
    EXPECT_LT(buffer.getMagnitude(1, 10, 22), deskRingOut);
    EXPECT_FALSE(transport.playing());
    EXPECT_EQ(transport.positionFrames(), 1000);
    render(32);
    EXPECT_LT(buffer.getMagnitude(0, 32), deskRingOut);
}

TEST_F(Transport, MonoSourceGoesToBothChannels)
{
    load({stem(1000, 1, constant(0.25f, 0.25f))});
    transport.play();
    render();
    EXPECT_NEAR(buffer.getSample(0, 5), 0.25f, 1e-6f);
    EXPECT_NEAR(buffer.getSample(1, 5), 0.25f, 1e-6f);
}

// A shorter stem beside a longer one: the set is as long as the longest, the short one silent past its end.
TEST_F(Transport, AShorterStemEndsInSilence)
{
    load({stem(4000, 2, constant(0.1f, 0.1f)), stem(1000, 2, constant(0.2f, 0.2f))});
    EXPECT_EQ(transport.lengthFrames(), 4000);
    transport.seekFrames(2000);
    transport.play();
    render();
    EXPECT_NEAR(buffer.getSample(0, 100), 0.1f, 1e-6f) << "only the longer stem is left";
}

// PlaybackEngine kept a replaced set until released; the deck frees the old set before it takes
// the next one's memory (StemDeckPlayer::load), so a reload never holds both.
TEST_F(Transport, AReloadFreesTheOldSet)
{
    load({stem(100000, 2, ramp(), true), stem(100000, 2, ramp(), true)});
    const auto twoStems = transport.deck().player().decodedBytes();
    EXPECT_GT(twoStems, 0);
    load({stem(100000, 2, ramp(), true)});
    decks.releaseRetired();
    EXPECT_NEAR((double)transport.deck().player().decodedBytes(), (double)twoStems / 2.0, (double)twoStems * 0.01);
    EXPECT_EQ(transport.sourceCount(), 1);
}

TEST_F(Transport, SeekIsClampedToTheTrack)
{
    load({stem(1000, 2, constant(0.1f, 0.1f))});
    transport.seekFrames(-5);
    EXPECT_EQ(transport.positionFrames(), 0);
    transport.seekFrames(5000);
    EXPECT_EQ(transport.positionFrames(), 1000);
}

TEST_F(Transport, NoAllocationInTheBlock)
{
    load({stem(100000, 2, constant(0.1f, 0.1f)), stem(100000, 1, constant(0.2f, 0.2f)), stem(100000, 2, ramp()),
          stem(100000, 2, ramp())});
    transport.deck().player().setStemGain(0, 0.7f);
    transport.play();
    buffer.setSize(2, blockSize);
    const juce::AudioSourceChannelInfo info(&buffer, 0, blockSize);
    {
        const alloccount::Scope counting;
        for (int block = 0; block < 100; ++block)
            decks.getNextAudioBlock(info);
    }
    EXPECT_EQ(alloccount::allocations.load(), 0);
    EXPECT_NEAR((double)transport.positionFrames(), 100 * blockSize, readAhead);
}

TEST_F(Transport, TheSecondDeckIsAnotherDeck)
{
    load({stem(10000, 2, constant(0.1f, 0.1f))});
    transport.select(1);
    EXPECT_EQ(transport.selected(), 1);
    EXPECT_EQ(transport.sourceCount(), 0) << "deck B holds nothing";
    transport.play();
    EXPECT_FALSE(decks.deck(0).player().isPlaying()) << "the transport acts on the selected deck only";
    transport.select(7);
    EXPECT_EQ(transport.selected(), 1) << "clamped to the decks there are";
}

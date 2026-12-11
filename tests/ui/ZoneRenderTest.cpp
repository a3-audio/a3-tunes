// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
// The engine rendered once per callback for the one JACK client, each port taking its channel: no JACK
// here, the callback is called by hand.
#include "ui/ZoneRender.h"

#include <gtest/gtest.h>

#include <atomic>
#include <thread>

namespace
{
// Writes the block's number into every channel, channel c offset by c * 1000: a block and a channel
// can be told from the samples.
class NumberedSource : public juce::AudioSource
{
public:
    void prepareToPlay(int block, double) override
    {
        preparedBlock = block;
        ++prepares;
    }
    void releaseResources() override {}
    void getNextAudioBlock(const juce::AudioSourceChannelInfo& info) override
    {
        ++blocks;
        for (int c = 0; c < info.buffer->getNumChannels(); ++c)
            juce::FloatVectorOperations::fill(info.buffer->getWritePointer(c, info.startSample),
                                              (float)(blocks.load() + 1000 * c), info.numSamples);
    }

    std::atomic<int> preparedBlock{0}, prepares{0}, blocks{0};
};

// What the client gets for one callback: the last sample of each of `ports` channels.
std::vector<float> pull(juce::AudioSource& source, int ports, int frames = 64)
{
    juce::AudioBuffer<float> out(ports, frames);
    out.clear();
    source.getNextAudioBlock(juce::AudioSourceChannelInfo(&out, 0, frames));
    std::vector<float> lasts;
    for (int c = 0; c < ports; ++c)
        lasts.push_back(out.getSample(c, frames - 1));
    return lasts;
}

constexpr double rate = 44100.0;

// MAIN's five ports, BOOTH's three and the phones' two, as ZoneClients maps them.
std::vector<int> allThree()
{
    auto ports = ZoneRender::channelsOf(OutputZone::main, 5);
    for (auto zone : {std::pair{OutputZone::booth, 3}, std::pair{OutputZone::phones, 2}})
        for (const auto channel : ZoneRender::channelsOf(zone.first, zone.second))
            ports.push_back(channel);
    return ports;
}
} // namespace

TEST(ZoneRender, EachPortPlaysItsZonesChannelOfOneRender)
{
    NumberedSource engine;
    ZoneRender render(engine);
    render.prepareToPlay(64, rate);
    EXPECT_EQ(engine.prepares.load(), 1);
    render.setPorts(allThree());

    const auto ports = pull(render, 10);
    EXPECT_EQ(engine.blocks.load(), 1) << "one render for all ten ports";
    const auto boothAt = 1000.0f * (float)zonelayout::first(OutputZone::booth);
    const auto phonesAt = 1000.0f * (float)zonelayout::first(OutputZone::phones);
    EXPECT_EQ(ports, (std::vector<float>{1, 1001, 2001, 3001, 4001, 1 + boothAt, 1001 + boothAt, 2001 + boothAt,
                                         1 + phonesAt, 1001 + phonesAt}));
}

// A zone that is off has no ports: the others' channels are the same as with it on.
TEST(ZoneRender, AZoneWithoutPortsLeavesTheOthersChannelsWhereTheyAre)
{
    NumberedSource engine;
    ZoneRender render(engine);
    render.prepareToPlay(64, rate);
    render.setPorts(ZoneRender::channelsOf(OutputZone::phones, 2));
    const auto phonesAt = 1000.0f * (float)zonelayout::first(OutputZone::phones);
    EXPECT_EQ(pull(render, 2), (std::vector<float>{1 + phonesAt, 1001 + phonesAt}));
}

TEST(ZoneRender, EveryCallbackRendersOnce)
{
    NumberedSource engine;
    ZoneRender render(engine);
    render.prepareToPlay(64, rate);
    render.setPorts(ZoneRender::channelsOf(OutputZone::main, 1));
    for (int i = 1; i <= 3; ++i)
        EXPECT_EQ(pull(render, 1)[0], (float)i);
    EXPECT_EQ(engine.blocks.load(), 3);
}

// More ports than the zone has channels (none can be: a zone has at most 31) are silence, never another zone's.
TEST(ZoneRender, PortsBeyondTheZoneAreSilent)
{
    NumberedSource engine;
    ZoneRender render(engine);
    render.prepareToPlay(64, rate);
    const auto channels = ZoneRender::channelsOf(OutputZone::phones, 3);
    EXPECT_EQ(channels[2], ZoneRender::silent);
    render.setPorts(channels);
    EXPECT_EQ(pull(render, 3)[2], 0.0f);
    EXPECT_EQ(pull(render, 5)[4], 0.0f) << "a port the map does not know is silent too";
}

// The engine is prepared only from the message thread and only when its block or rate changes.
TEST(ZoneRender, TheEngineIsPreparedOnceFromTheMessageThreadOnly)
{
    NumberedSource engine;
    ZoneRender render(engine);
    render.prepareToPlay(256, rate);
    render.prepareToPlay(256, rate);
    EXPECT_EQ(engine.prepares.load(), 1);
    std::thread jackThread([&] { render.prepareToPlay(512, rate); });
    jackThread.join();
    EXPECT_EQ(engine.prepares.load(), 1) << "JACK's thread never prepares the engine";
    render.prepareToPlay(512, rate);
    EXPECT_EQ(engine.prepares.load(), 2);
    EXPECT_EQ(engine.preparedBlock.load(), 512);
}

// A JACK block larger than the one prepared still plays whole (the fallback until the next prepare).
TEST(ZoneRender, ABlockLargerThanPreparedPlaysWhole)
{
    NumberedSource engine;
    ZoneRender render(engine);
    render.prepareToPlay(64, rate);
    render.setPorts(ZoneRender::channelsOf(OutputZone::main, 1));
    EXPECT_EQ(pull(render, 1, 1024)[0], 1.0f);
}

// Before the engine is prepared the ports play silence and the engine is never pulled.
TEST(ZoneRender, UnpreparedIsSilence)
{
    NumberedSource engine;
    ZoneRender render(engine);
    render.setPorts(ZoneRender::channelsOf(OutputZone::main, 2));
    EXPECT_EQ(pull(render, 2), (std::vector<float>{0.0f, 0.0f}));
    EXPECT_EQ(engine.blocks.load(), 0);
}

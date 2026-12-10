// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
// The engine rendered once per cycle for three JACK clients (MAIN, BOOTH, PHONES), each taking its
// zone's channels: no JACK here, the clients' callbacks are called by hand, in any order.
#include "ui/ZoneFanout.h"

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

struct Clock
{
    double ms = 0.0;
    std::function<double()> fn()
    {
        return [this] { return ms; };
    }
};

// What a zone's client gets for one callback: `ports` channels of `frames`.
std::vector<float> pull(juce::AudioSource& tap, int ports, int frames = 64)
{
    juce::AudioBuffer<float> out(ports, frames);
    out.clear();
    tap.getNextAudioBlock(juce::AudioSourceChannelInfo(&out, 0, frames));
    std::vector<float> firsts;
    for (int c = 0; c < ports; ++c)
        firsts.push_back(out.getSample(c, frames - 1));
    return firsts;
}

constexpr double rate = 44100.0;
const double blockMs = 64 * 1000.0 / rate;
} // namespace

TEST(ZoneFanout, EachZoneTakesItsOwnChannelsOfOneRender)
{
    NumberedSource engine;
    Clock clock;
    ZoneFanout fanout(engine, clock.fn());
    fanout.prepare(64, rate);
    EXPECT_EQ(engine.prepares.load(), 1);

    const auto main = pull(fanout.tap(OutputZone::main), 5);
    const auto booth = pull(fanout.tap(OutputZone::booth), 3);
    const auto phones = pull(fanout.tap(OutputZone::phones), 2);
    EXPECT_EQ(engine.blocks.load(), 1) << "one render for the three of them";
    EXPECT_EQ(main, (std::vector<float>{1, 1001, 2001, 3001, 4001}));
    const auto boothAt = (float)(1000 * zonelayout::first(OutputZone::booth));
    EXPECT_EQ(booth, (std::vector<float>{1 + boothAt, 1001 + boothAt, 2001 + boothAt}));
    const auto phonesAt = (float)(1000 * zonelayout::first(OutputZone::phones));
    EXPECT_EQ(phones, (std::vector<float>{1 + phonesAt, 1001 + phonesAt}));
}

// A zone that comes again has had its block: the next cycle renders, whoever comes first.
TEST(ZoneFanout, TheFirstZoneOfTheNextCycleRendersInAnyOrder)
{
    NumberedSource engine;
    Clock clock;
    ZoneFanout fanout(engine, clock.fn());
    fanout.prepare(64, rate);
    pull(fanout.tap(OutputZone::main), 1);
    pull(fanout.tap(OutputZone::phones), 1);
    clock.ms += blockMs;
    EXPECT_EQ(pull(fanout.tap(OutputZone::phones), 1)[0], 2.0f + 1000 * zonelayout::first(OutputZone::phones));
    EXPECT_EQ(pull(fanout.tap(OutputZone::main), 1)[0], 2.0f) << "the same cycle's block";
    EXPECT_EQ(engine.blocks.load(), 2);
}

// A zone that missed a cycle (its client came late) does not take the old block in the next one: more
// than half a block since the last render is a new cycle.
TEST(ZoneFanout, ALateZoneGetsTheNewCyclesBlockNotTheOldOne)
{
    NumberedSource engine;
    Clock clock;
    ZoneFanout fanout(engine, clock.fn());
    fanout.prepare(64, rate);
    pull(fanout.tap(OutputZone::main), 1);
    clock.ms += blockMs;
    EXPECT_EQ(pull(fanout.tap(OutputZone::booth), 1)[0], 2.0f + 1000 * zonelayout::first(OutputZone::booth));
    EXPECT_EQ(pull(fanout.tap(OutputZone::main), 1)[0], 2.0f);
}

// A zone alone (the others' clients closed) renders every time it comes.
TEST(ZoneFanout, OneZoneAloneRendersEveryCycle)
{
    NumberedSource engine;
    Clock clock;
    ZoneFanout fanout(engine, clock.fn());
    fanout.prepare(64, rate);
    for (int i = 1; i <= 3; ++i)
        EXPECT_EQ(pull(fanout.tap(OutputZone::phones), 1)[0], (float)i + 1000 * zonelayout::first(OutputZone::phones));
}

// More ports than the zone has channels (none can be: a zone has at most 31) are silence, never another zone's.
TEST(ZoneFanout, PortsBeyondTheZoneAreSilent)
{
    NumberedSource engine;
    Clock clock;
    ZoneFanout fanout(engine, clock.fn());
    fanout.prepare(64, rate);
    const auto phones = pull(fanout.tap(OutputZone::phones), 3);
    EXPECT_EQ(phones[2], 0.0f);
}

// Each client prepares its source when it opens and when JACK's block changes; the engine is prepared
// only from the message thread and only when its block or rate changes: a second client opening at the
// same block does not prepare it again under the first one.
TEST(ZoneFanout, TheEngineIsPreparedOnceFromTheMessageThreadOnly)
{
    NumberedSource engine;
    Clock clock;
    ZoneFanout fanout(engine, clock.fn());
    fanout.tap(OutputZone::main).prepareToPlay(256, rate);
    fanout.tap(OutputZone::booth).prepareToPlay(256, rate);
    fanout.tap(OutputZone::phones).prepareToPlay(256, rate);
    EXPECT_EQ(engine.prepares.load(), 1);
    std::thread jackThread([&] { fanout.tap(OutputZone::main).prepareToPlay(512, rate); });
    jackThread.join();
    EXPECT_EQ(engine.prepares.load(), 1) << "JACK's thread never prepares the engine";
    fanout.tap(OutputZone::main).prepareToPlay(512, rate);
    EXPECT_EQ(engine.prepares.load(), 2);
    EXPECT_EQ(engine.preparedBlock.load(), 512);
}

// A JACK block larger than the one prepared still plays whole (the fallback until the next prepare).
TEST(ZoneFanout, ABlockLargerThanPreparedPlaysWhole)
{
    NumberedSource engine;
    Clock clock;
    ZoneFanout fanout(engine, clock.fn());
    fanout.prepare(64, rate);
    const auto main = pull(fanout.tap(OutputZone::main), 1, 1024);
    EXPECT_EQ(main[0], 1.0f);
}

// Before the engine is prepared a zone plays silence and the engine is never pulled.
TEST(ZoneFanout, UnpreparedIsSilence)
{
    NumberedSource engine;
    Clock clock;
    ZoneFanout fanout(engine, clock.fn());
    EXPECT_EQ(pull(fanout.tap(OutputZone::main), 2), (std::vector<float>{0.0f, 0.0f}));
    EXPECT_EQ(engine.blocks.load(), 0);
}

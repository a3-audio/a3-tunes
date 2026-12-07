// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "ui/AudioBlock.h"

#include <gtest/gtest.h>

#include <vector>

namespace
{
using audioblock::Command;

// The device as BlockControl sees it: what ran, what the clients were told, what reopened, and the
// frames per callback the device reports (set by the test, as PipeWire would move it).
struct FakeDevice
{
    std::vector<Command> ran;
    std::vector<juce::String> latencies;
    std::vector<int> reopened;
    int exitCode = 0;
    juce::String reopenRefusal;
    int frames = 0;
    double nowMs = 0.0;

    BlockDevice hooks()
    {
        BlockDevice device;
        device.run = [this](const Command& command) {
            ran.push_back(command);
            return exitCode;
        };
        device.setClientLatency = [this](const juce::String& latency) { latencies.push_back(latency); };
        device.reopen = [this](int block) {
            reopened.push_back(block);
            return reopenRefusal;
        };
        device.current = [this] { return frames; };
        device.nowMs = [this] { return nowMs; };
        return device;
    }
};

Command force(int frames)
{
    return {"pw-metadata", "-n", "settings", "0", "clock.force-quantum", juce::String(frames)};
}
} // namespace

// The choices the maintainer asked for, 128 by default; 64 is marked as over budget with two decks
// (slice 4: worst block 1.93-2.34 ms at 128 against 2.90 ms; at 64 over its 1.45 ms).
TEST(AudioBlock, ChoicesAndTheirTexts)
{
    EXPECT_EQ(audioblock::choices(), (std::vector<int>{64, 128, 256, 512}));
    EXPECT_EQ(audioblock::defaultFrames, 128);
    EXPECT_TRUE(audioblock::offered(256));
    EXPECT_FALSE(audioblock::offered(100));
    EXPECT_FALSE(audioblock::offered(1024));
    EXPECT_TRUE(audioblock::overBudgetWithTwoDecks(64));
    for (int frames : {128, 256, 512})
        EXPECT_FALSE(audioblock::overBudgetWithTwoDecks(frames)) << frames;
    EXPECT_EQ(audioblock::choiceText(128, 44100.0), "128 frames (2.9 ms)");
    EXPECT_EQ(audioblock::choiceText(512, 44100.0), "512 frames (11.6 ms)");
    EXPECT_EQ(audioblock::choiceText(64, 44100.0), "64 frames (1.5 ms), over budget with two decks");
}

// Core's way on PipeWire (a3-core app/AudioTiming.h): the graph's forced quantum, and the JACK client's
// node.latency to match (they change together, or plugins hosted at the old size stop following).
TEST(AudioBlock, CommandsAreCoresForcedQuantumAndTheClientsLatency)
{
    EXPECT_EQ(audioblock::forceQuantumCommand(128), force(128));
    EXPECT_EQ(audioblock::forceQuantumCommand(512), force(512));
    EXPECT_EQ(audioblock::clientLatency(128, 44100.0), "128/44100");
    EXPECT_EQ(audioblock::clientLatency(64, 48000.0), "64/48000");
}

// At start, before the device opens: the stored block is forced and the client told; nothing reopens
// (the device opens after this, at that block).
TEST(BlockControl, StartForcesTheStoredBlockBeforeTheDeviceOpens)
{
    FakeDevice fake;
    BlockControl control;
    control.attach(fake.hooks());
    control.start(256);
    EXPECT_EQ(fake.ran, (std::vector<Command>{force(256)}));
    EXPECT_EQ(fake.latencies, (std::vector<juce::String>{"256/44100"}));
    EXPECT_TRUE(fake.reopened.empty());
    EXPECT_EQ(control.chosen(), 256);
}

// A block not offered (a hand-edited settings file) starts at the default.
TEST(BlockControl, StartWithABlockNotOfferedTakesTheDefault)
{
    FakeDevice fake;
    BlockControl control;
    control.attach(fake.hooks());
    control.start(100);
    EXPECT_EQ(fake.ran, (std::vector<Command>{force(128)}));
    EXPECT_EQ(control.chosen(), 128);
}

// A choice: the client's latency, the forced quantum, then the device reopened so the new client takes
// both and the engine is prepared at the new size.
TEST(BlockControl, ApplyForcesTellsTheClientAndReopens)
{
    FakeDevice fake;
    BlockControl control;
    control.attach(fake.hooks());
    control.start(128);
    fake.ran.clear();
    fake.latencies.clear();
    const auto result = control.apply(256);
    EXPECT_TRUE(result.wasOk()) << result.getErrorMessage();
    EXPECT_EQ(fake.ran, (std::vector<Command>{force(256)}));
    EXPECT_EQ(fake.latencies, (std::vector<juce::String>{"256/44100"}));
    EXPECT_EQ(fake.reopened, (std::vector<int>{256}));
    EXPECT_EQ(control.chosen(), 256);
}

// Down, then back up: back up is forced too, never a release (force-quantum 0). Clients with
// node.lock-quantum keep a running graph down where it is otherwise (2026-11-07 on the rig).
TEST(BlockControl, BackUpIsForcedNotReleased)
{
    FakeDevice fake;
    BlockControl control;
    control.attach(fake.hooks());
    control.start(128);
    ASSERT_TRUE(control.apply(64).wasOk());
    ASSERT_TRUE(control.apply(128).wasOk());
    EXPECT_EQ(fake.ran.back(), force(128));
    for (const auto& command : fake.ran)
        EXPECT_NE(command.back(), "0") << "no release";
}

TEST(BlockControl, ABlockNotOfferedIsRefusedAndNothingRuns)
{
    FakeDevice fake;
    BlockControl control;
    control.attach(fake.hooks());
    control.start(128);
    fake.ran.clear();
    const auto result = control.apply(100);
    EXPECT_TRUE(result.failed());
    EXPECT_TRUE(fake.ran.empty());
    EXPECT_TRUE(fake.reopened.empty());
    EXPECT_EQ(control.chosen(), 128);
}

// pw-metadata failed (no PipeWire: a plain JACK server, or the tool missing): said in plain words,
// the choice unchanged, the device left alone.
TEST(BlockControl, AFailedForceIsSaidAndChangesNothing)
{
    FakeDevice fake;
    BlockControl control;
    control.attach(fake.hooks());
    control.start(128);
    fake.exitCode = 1;
    const auto result = control.apply(256);
    ASSERT_TRUE(result.failed());
    EXPECT_TRUE(result.getErrorMessage().contains("pw-metadata")) << result.getErrorMessage();
    EXPECT_TRUE(result.getErrorMessage().contains("256")) << result.getErrorMessage();
    EXPECT_TRUE(fake.reopened.empty());
    EXPECT_EQ(control.chosen(), 128);
}

TEST(BlockControl, ARefusedReopenIsSaid)
{
    FakeDevice fake;
    BlockControl control;
    control.attach(fake.hooks());
    control.start(128);
    fake.reopenRefusal = "JACK went away";
    const auto result = control.apply(256);
    ASSERT_TRUE(result.failed());
    EXPECT_TRUE(result.getErrorMessage().contains("JACK went away")) << result.getErrorMessage();
}

TEST(BlockControl, WithoutADeviceNothingIsApplied)
{
    BlockControl control;
    EXPECT_FALSE(control.attached());
    EXPECT_TRUE(control.apply(256).failed());
    EXPECT_EQ(control.inEffect(), 0);
    EXPECT_TRUE(control.status().contains("No audio device")) << control.status();
}

// What the settings show is the device's own number, not the choice; a device that keeps another block
// is said, once PipeWire had a moment to move.
TEST(BlockControl, StatusIsWhatTheDeviceRuns)
{
    FakeDevice fake;
    BlockControl control;
    control.attach(fake.hooks());
    control.start(128);
    fake.frames = 128;
    EXPECT_EQ(control.inEffect(), 128);
    EXPECT_EQ(control.status(), "In effect: 128 frames (2.9 ms)");

    fake.frames = 0;
    EXPECT_TRUE(control.status().contains("No audio device")) << control.status();

    fake.frames = 128;
    ASSERT_TRUE(control.apply(64).wasOk());
    EXPECT_TRUE(control.status().contains("Applying")) << "a moment for the graph: " << control.status();
    fake.nowMs += BlockControl::settleMs + 1.0;
    const auto refused = control.status();
    EXPECT_TRUE(refused.contains("128 frames")) << refused;
    EXPECT_TRUE(refused.contains("not 64")) << refused;
    EXPECT_TRUE(refused.contains("lock-quantum")) << "says what may hold it: " << refused;

    fake.frames = 64;
    EXPECT_EQ(control.status(), "In effect: 64 frames (1.5 ms), over budget with two decks");
}

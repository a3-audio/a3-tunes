// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "AudioBlock.h"

#include <algorithm>

namespace audioblock
{
namespace
{
// The block's length in ms, one decimal: what Settings shows beside the frames.
juce::String millisecondsText(int frames, double sampleRate)
{
    return juce::String(1000.0 * frames / sampleRate, 1) + " ms";
}

juce::String commandText(const Command& command)
{
    juce::StringArray words;
    for (const auto& word : command)
        words.add(word);
    return words.joinIntoString(" ");
}

juce::String failedText(const Command& command, int exitCode)
{
    return commandText(command) + (exitCode < 0 ? juce::String(" could not be started") : " failed (exit " + juce::String(exitCode) + ")");
}
} // namespace

const std::vector<int>& choices()
{
    static const std::vector<int> blocks{64, 128, 256, 512};
    return blocks;
}

bool offered(int frames)
{
    const auto& all = choices();
    return std::find(all.begin(), all.end(), frames) != all.end();
}

bool overBudgetWithTwoDecks(int frames)
{
    return frames < defaultFrames;
}

juce::String choiceText(int frames, double sampleRate)
{
    auto text = juce::String(frames) + " frames (" + millisecondsText(frames, sampleRate) + ")";
    if (overBudgetWithTwoDecks(frames))
        text << ", over budget with two decks";
    return text;
}

Command forceQuantumCommand(int frames)
{
    return {"pw-metadata", "-n", "settings", "0", "clock.force-quantum", juce::String(frames)};
}

juce::String clientLatency(int frames, double sampleRate)
{
    return juce::String(frames) + "/" + juce::String(juce::roundToInt(sampleRate));
}

} // namespace audioblock

void BlockControl::attach(BlockDevice hooks)
{
    device = std::move(hooks);
}

bool BlockControl::attached() const
{
    return device.run != nullptr && device.setClientLatency != nullptr && device.reopen != nullptr && device.current != nullptr;
}

double BlockControl::now() const
{
    return device.nowMs != nullptr ? device.nowMs() : juce::Time::getMillisecondCounterHiRes();
}

void BlockControl::start(int frames)
{
    wanted = audioblock::offered(frames) ? frames : audioblock::defaultFrames;
    if (!attached())
        return;
    device.setClientLatency(audioblock::clientLatency(wanted, device.sampleRate));
    const auto command = audioblock::forceQuantumCommand(wanted);
    if (const auto exit = device.run(command); exit != 0)
        lastProblem = "Block " + juce::String(wanted) + " not forced at start: " + audioblock::failedText(command, exit)
                      + ". The device runs at the graph's own quantum.";
    appliedAtMs = now();
}

juce::Result BlockControl::apply(int frames)
{
    if (!attached())
        return juce::Result::fail("Block not set: no audio device is open");
    if (!audioblock::offered(frames))
        return juce::Result::fail("Block not set: " + juce::String(frames) + " frames is not a choice");
    const auto command = audioblock::forceQuantumCommand(frames);
    if (const auto exit = device.run(command); exit != 0)
    {
        lastProblem = "Block " + juce::String(frames) + " not set: " + audioblock::failedText(command, exit)
                      + " (is PipeWire running? A plain JACK server sets its own period). Still "
                      + juce::String(wanted) + " frames.";
        return juce::Result::fail(lastProblem);
    }
    device.setClientLatency(audioblock::clientLatency(frames, device.sampleRate));
    wanted = frames;
    appliedAtMs = now();
    lastProblem.clear();
    if (const auto refusal = device.reopen(frames); refusal.isNotEmpty())
    {
        lastProblem = "Block " + juce::String(frames) + " forced, but the audio device did not open again: " + refusal;
        return juce::Result::fail(lastProblem);
    }
    return juce::Result::ok();
}

int BlockControl::inEffect() const
{
    return attached() ? std::max(0, device.current()) : 0;
}

juce::String BlockControl::status() const
{
    if (lastProblem.isNotEmpty())
        return lastProblem;
    const auto running = inEffect();
    if (running <= 0)
        return "No audio device open: the block applies when one is.";
    const auto text = audioblock::choiceText(running, device.sampleRate);
    if (running == wanted)
        return "In effect: " + text;
    if (now() - appliedAtMs < settleMs)
        return "Applying " + juce::String(wanted) + " frames (the device runs " + juce::String(running) + " now)";
    return "The device runs " + text + ", not " + juce::String(wanted)
           + ": PipeWire kept its quantum (another client may hold it with node.lock-quantum, or the graph's "
             "clock.max-quantum is lower).";
}

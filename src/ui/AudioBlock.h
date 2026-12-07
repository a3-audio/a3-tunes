// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <juce_core/juce_core.h>

#include <functional>
#include <vector>

// The audio block (frames per callback) Tunes plays at, chosen in Settings > OUTPUT, the way A3 Core's
// engine sets its block on PipeWire (a3-core app/AudioTiming.h, TimingControl.h): the graph's quantum
// forced through PipeWire's settings metadata (pw-metadata -n settings 0 clock.force-quantum N), live.
// Two rules from the rig come with it:
// - Every change forces its value, going back up too; never a release (force-quantum 0). Clients with
//   node.lock-quantum (StemDeck, the engine) keep a running graph where it is when the force is only
//   released (2026-11-07: 64 -> 128 "set", the graph stayed at 64).
// - The quantum and the JACK client's node.latency change together (2026-10-25: a forced quantum above
//   node.latency left REAPER's plugins deaf). Tunes' client is JUCE's JACK device on pipewire-jack,
//   which takes PIPEWIRE_LATENCY when it opens: so the latency is set for the clients opened from now
//   on and the device is opened again.
// JUCE's JACK device has no buffer size of its own (its open ignores it): what it reports is the
// graph's quantum now, and that is what Settings shows.
// Unlike Core, Tunes forces its block at start also at the default: it ships no PipeWire configuration
// of its own whose quantum the default would be.
namespace audioblock
{
constexpr int defaultFrames = 128;
const std::vector<int>& choices(); // 64, 128, 256, 512
bool offered(int frames);
// Measured in slice 4 (DeckEngineTest.BlockTimeWithTwoDecks, both decks with key lock, loops, shots and
// the desk): the worst block 1.93-2.34 ms at 128 frames against its 2.90 ms; at 64 over its 1.45 ms.
bool overBudgetWithTwoDecks(int frames);
// "128 frames (2.9 ms)"; 64: "64 frames (1.5 ms), over budget with two decks".
juce::String choiceText(int frames, double sampleRate);

using Command = std::vector<juce::String>;
Command forceQuantumCommand(int frames); // pw-metadata -n settings 0 clock.force-quantum <frames>
// PIPEWIRE_LATENCY for a JACK client on pipewire-jack: "128/44100".
juce::String clientLatency(int frames, double sampleRate);
} // namespace audioblock

// The device as BlockControl drives it: the application's (GuiMain), a fake in the tests.
struct BlockDevice
{
    std::function<int(const audioblock::Command&)> run;        // the exit code; -1 when it could not start
    std::function<void(const juce::String&)> setClientLatency; // for the JACK clients opened from now on
    std::function<juce::String(int frames)> reopen;            // the device again: empty, or why not
    std::function<int()> current;                              // frames per callback now; 0: no device open
    std::function<double()> nowMs;                             // a clock; none: juce::Time's
    double sampleRate = 44100.0;
};

// Message thread only.
class BlockControl
{
public:
    // How long PipeWire is given to move the graph before a different block is called a refusal.
    static constexpr double settleMs = 1500.0;

    void attach(BlockDevice);
    bool attached() const;
    // At start, before the device opens: the stored block (the default when it is not offered) forced,
    // the client's latency with it. Nothing reopens.
    void start(int frames);
    // A choice: the forced quantum, then (once PipeWire took it) the client's latency and the device reopened. Refused (nothing runs)
    // when it is not offered or no device is attached; a failed command or reopen is said in plain words.
    juce::Result apply(int frames);
    int chosen() const { return wanted; }
    // What the device runs now; 0 when none is open.
    int inEffect() const;
    // One line for Settings: "In effect: 128 frames (2.9 ms)", "Applying ...", or what the device runs
    // instead of the choice and what may hold it.
    juce::String status() const;

private:
    double now() const;

    BlockDevice device;
    juce::String lastProblem; // the last start or apply that failed; cleared by one that works
    int wanted = audioblock::defaultFrames;
    double appliedAtMs = -1.0e12;
};

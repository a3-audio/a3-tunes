// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "ZoneLayout.h"

#include <juce_audio_basics/juce_audio_basics.h>

#include <array>
#include <atomic>
#include <functional>
#include <memory>

// The engine rendered once per cycle for three JACK clients. Each client (MAIN, BOOTH, PHONES; one
// a3::links::JackOutput each) plays its tap, an AudioSource that copies its zone's channels
// (zonelayout) out of the engine's one render. Whoever comes first in a cycle renders; a zone that comes
// again has had its block, so it starts the next cycle; and more than half a block since the last render
// is a new cycle too (a zone whose client missed one does not take the old block). The clients' process
// callbacks may run on different threads at once: the render and the copies are under a spin lock (the
// second waits for at most one render, never for the message thread). Without a cycle number from JACK
// (JackOutput gives the source none), that time and the zones' marks are what tell the cycles apart.
//
// Threads: prepare (and a tap's prepareToPlay, which JackOutput calls when it opens) on the message thread
// only, and only when the block or rate changes: a client opening beside running ones does not prepare
// the engine under them. JackOutput also calls prepareToPlay from JACK's thread when the server's block
// changes: ignored there (the engine plays a block of any size in pieces; the next reopen prepares it).
// The taps' getNextAudioBlock on the audio threads: no allocation up to maxFrames, no lock but the spin.
class ZoneFanout
{
public:
    static constexpr int maxFrames = 8192;

    // `nowMs`: a clock; none: juce::Time's high-resolution one.
    explicit ZoneFanout(juce::AudioSource& engine, std::function<double()> nowMs = {});
    ~ZoneFanout();

    void prepare(int blockSize, double sampleRate);
    int preparedBlock() const { return block; }
    double preparedRate() const { return rate; }
    juce::AudioSource& tap(OutputZone);

private:
    class Tap;
    void pull(OutputZone, const juce::AudioSourceChannelInfo&);
    void renderIfNewCycle(OutputZone, int frames);
    double now() const;

    juce::AudioSource& engine;
    std::function<double()> clock;
    std::array<std::unique_ptr<Tap>, 3> taps;
    juce::AudioBuffer<float> rendered;
    juce::SpinLock lock;
    std::atomic<bool> ready{false};
    unsigned taken = 0b111; // the zones that took the current render; all: none to take
    double renderedAtMs = -1.0e12;
    int block = 0;
    double rate = 0.0;
};

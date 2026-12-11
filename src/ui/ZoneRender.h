// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "ZoneLayout.h"

#include <juce_audio_basics/juce_audio_basics.h>

#include <atomic>
#include <vector>

// What A3 Tunes' one JACK client plays (ZoneClients.h): the engine rendered once per callback into all the
// zones' channels (zonelayout), and each of the client's ports given the channel it is mapped to. The one
// client has one callback, so there is no second thread to wait for, no lock and no guessing of cycles
// (the three clients of 2026-12-09 shared a render through a spin lock and a time heuristic, and missed
// cycles on a laptop).
//
// Threads: setPorts and prepareToPlay on the message thread, while the client is closed (the client calls
// prepareToPlay when it opens, before it starts). JackOutput also calls prepareToPlay from JACK's thread
// when the server's block changes: ignored there (the engine plays a block of any size in pieces; the next
// open prepares it). getNextAudioBlock on the audio thread: no allocation up to maxFrames, no lock.
class ZoneRender : public juce::AudioSource
{
public:
    static constexpr int maxFrames = 8192;
    static constexpr int silent = -1; // a port without a channel

    explicit ZoneRender(juce::AudioSource& engine);
    ~ZoneRender() override = default;

    // The engine channel each port plays, in port order; `silent`: none. Only while the client is closed.
    void setPorts(std::vector<int> channels);
    // The channels of `count` ports of a zone, in order: the zone's first channel on; beyond the zone's width silent.
    static std::vector<int> channelsOf(OutputZone, int count);

    void prepareToPlay(int blockSize, double sampleRate) override;
    void releaseResources() override {}
    void getNextAudioBlock(const juce::AudioSourceChannelInfo&) override;

    int preparedBlock() const { return block; }
    double preparedRate() const { return rate; }

private:
    juce::AudioSource& engine;
    juce::AudioBuffer<float> rendered;
    std::vector<int> mapped;
    std::atomic<bool> ready{false};
    int block = 0;
    double rate = 0.0;
};

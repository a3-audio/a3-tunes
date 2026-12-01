// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "SpeakerOutput.h"

#include <a3-links/JackOutput.h>

#include <juce_audio_basics/juce_audio_basics.h>
#include <juce_events/juce_events.h>

#include <functional>

// The engine as the speakers' JACK client plays it: prepared from the message thread only. The
// client prepares its source again from JACK's own thread when the server's block size changes;
// that would race the message thread's changes to the preview (a layout, a stem set). The engine
// plays a block of any size in pieces of the one it was prepared for, so it stays as it is then.
class PreparedOnMessageThread : public juce::AudioSource
{
public:
    explicit PreparedOnMessageThread(juce::AudioSource& engine) : engine(engine) {}

    void prepareToPlay(int blockSize, double sampleRate) override;
    void releaseResources() override;
    void getNextAudioBlock(const juce::AudioSourceChannelInfo& info) override { engine.getNextAudioBlock(info); }

private:
    juce::AudioSource& engine;
};

// The speakers' own JACK client (a3-library's JackOutput, the one StemDeck's decks use): output
// ports named as the Core names a zone's, the engine moved onto it off the application's device
// while the speakers play there, each port linked to its playback port and the links kept (a card
// unplugged and back, a peer restarted). When the JACK server itself goes (PipeWire restarted), the
// client is opened again, with the same ports and links, once a server is back. Message thread only.
// The dead client is closed at the next tick, before it opens again: with jack2's libjack, any other
// jack_client_open in this process before that frees the dead client under us (the application's
// JUCE device does not reopen by itself, so nothing else opens in between).
class JackSpeakers : private juce::Timer
{
public:
    // `engineOnDevice(false)` takes the engine off the application's device, `true` gives it back.
    JackSpeakers(juce::AudioSource& engine, std::function<void(bool)> engineOnDevice,
                 juce::String clientName = "A3 Tunes");
    ~JackSpeakers() override;

    SpeakerPorts hooks();
    bool running() const { return client.isRunning(); }
    const a3::links::JackOutput& jack() const { return client; }

    static constexpr int reopenEveryMs = 1000;

private:
    juce::String open(const juce::StringArray& ports);
    void close();
    void link(const juce::StringArray& peers);
    void timerCallback() override;

    PreparedOnMessageThread source;
    std::function<void(bool)> engineOnDevice;
    const juce::String name;
    a3::links::JackOutput client;
    juce::StringArray wanted; // the ports while the speakers play here; empty when closed
    a3::links::LinkMap links;
    bool deviceHasEngine = true;
};

// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "ZoneFanout.h"
#include "ZoneOutputs.h"

#include <a3-links/JackOutput.h>

#include <juce_events/juce_events.h>

#include <array>

// The three outputs' JACK clients (a3-library's JackOutput, the one StemDeck's decks use): "<prefix> Main",
// "<prefix> Booth" and "<prefix> Phones", each with the output ports ZoneOutputs names, all playing one
// engine through a ZoneFanout (one render per cycle, each client its zone's channels). Tunes links none of
// their ports: the routing is PipeWire's (WirePlumber, qjackctl, pw-link), as for StemDeck and A3 Core.
// JACK must run at 44.1 kHz: a client on another rate is closed again and says why.
//
// When the JACK server goes (PipeWire restarted), every client that was open is opened again, with its
// ports, once a server is back. The dead clients are closed at the next tick, before any opens again: with
// jack2's libjack, another jack_client_open in this process before that frees a dead client under us.
// Message thread only.
class ZoneClients : private juce::Timer
{
public:
    explicit ZoneClients(juce::AudioSource& engine, juce::String clientPrefix = "A3 Tunes");
    ~ZoneClients() override;

    ZonePorts hooks();
    bool running(OutputZone zone) const { return client(zone).isRunning(); }
    // Every open client closed and opened again with its ports (a new client takes PIPEWIRE_LATENCY, which
    // the block sets); empty, or why one did not open.
    juce::String reopenAll();
    // The graph's block as a running client reports it; 0 while none runs.
    int blockSize() const;

    static constexpr int reopenEveryMs = 1000;
    static constexpr double sampleRate = 44100.0;

private:
    a3::links::JackOutput& client(OutputZone zone) { return clients[(size_t)zone]; }
    const a3::links::JackOutput& client(OutputZone zone) const { return clients[(size_t)zone]; }
    juce::String nameOf(OutputZone) const;
    juce::String open(OutputZone, const juce::StringArray& ports);
    void close(OutputZone);
    void timerCallback() override;

    ZoneFanout fanout;
    const juce::String prefix;
    std::array<a3::links::JackOutput, 3> clients;
    std::array<juce::StringArray, 3> wanted; // a zone's ports while its client should run; empty: closed
};

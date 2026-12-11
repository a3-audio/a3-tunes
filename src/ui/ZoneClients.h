// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "ZoneOutputs.h"
#include "ZoneRender.h"

#include <a3-links/JackOutput.h>

#include <juce_events/juce_events.h>

#include <array>

// The outputs' one JACK client (a3-library's JackOutput, the one StemDeck's decks use), named "<prefix>"
// (default "A3 Tunes"): the output ports of every zone that is on, as ZoneOutputs names them (main_sub ...,
// booth_..., phones_L, phones_R), all played by one callback that renders the engine once (ZoneRender).
// One client, not one per zone: PipeWire called three clients' callbacks on three threads with no cycle
// number between them, and sharing one render among them cost more than it saved (2026-12-11). A zone
// opened, changed or closed opens the client again with the ports of all the zones then on (the others
// play again a moment later). Tunes links none of the ports: the routing is PipeWire's (WirePlumber,
// qjackctl, pw-link), as for StemDeck and A3 Core. JACK must run at 44.1 kHz: a client on another rate is
// closed again and says why.
//
// When the JACK server goes (PipeWire restarted), the client is opened again with its ports once a server
// is back. The dead client is closed at the next tick, before any opens again: with jack2's libjack,
// another jack_client_open in this process before that frees a dead client under us. Message thread only.
class ZoneClients : private juce::Timer
{
public:
    explicit ZoneClients(juce::AudioSource& engine, juce::String clientName = "A3 Tunes");
    ~ZoneClients() override;

    ZonePorts hooks();
    // The zone's ports are on the running client.
    bool running(OutputZone zone) const { return client.isRunning() && !wanted[(size_t)zone].isEmpty(); }
    // The client closed and opened again with its ports (a new client takes PIPEWIRE_LATENCY, which the
    // block sets); empty, or why it did not open.
    juce::String reopenAll();
    // The graph's block as the running client reports it; 0 while none runs.
    int blockSize() const;

    static constexpr int reopenEveryMs = 1000;
    static constexpr double sampleRate = 44100.0;

private:
    juce::String open(OutputZone, const juce::StringArray& ports);
    void close(OutputZone);
    // The client with the ports of every zone that has some; closed when none has. Empty, or why not.
    juce::String openWanted();
    void timerCallback() override;

    ZoneRender render;
    const juce::String name;
    a3::links::JackOutput client;
    std::array<juce::StringArray, 3> wanted; // a zone's ports while it should play; empty: none
};

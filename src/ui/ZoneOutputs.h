// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "Settings.h"
#include "SpeakerDecoder.h"
#include "SpeakerLayouts.h"
#include "ZoneSink.h"

#include <array>
#include <functional>
#include <memory>

// The three outputs' JACK clients as ZoneOutputs drives them (ZoneClients in the application, a fake in
// the tests): one client per zone, its output ports named as A3 Core names a zone's.
struct ZonePorts
{
    // Opens the zone's client with these ports, or opens it again with others; empty when it runs, else why not.
    std::function<juce::String(OutputZone, const juce::StringArray& ports)> open;
    std::function<void(OutputZone)> close;
};

// MAIN, BOOTH and PHONES from the settings, all three at once (OUTPUT, 2026-12-09). MAIN and BOOTH decode a
// speaker layout each (SpeakerDecoder: MAIN its main zone, BOOTH its booth zone where it has one, as a3-core
// decodes them), tuned as Settings says (each zone's order, decoder weight, sub and crossover); the phones
// are the binaural pair with its headphone curve. Each zone plays on a JACK client of its own whose ports
// are the decoder's (main_sub, main_top_1 ...; booth_sub ...; phones_L, phones_R); their routing is
// PipeWire's, Tunes links nothing. The decks are encoded at the highest order of the outputs that play.
//
// A zone without a saved layout takes the default: MAIN the first layout found that can be read (the shipped
// one on a machine with A3 Core), BOOTH MAIN's (as a3-core defaults its booth to the main variant). A layout
// that cannot be read changes nothing for its zone: what played plays on (with nothing before, the zone is
// silent and its client closed), and problem() says why. Message thread only.
class ZoneOutputs
{
public:
    ZoneOutputs(ZoneSink*, LayoutPlaces);
    ~ZoneOutputs();

    // The clients; the saved settings are applied by the caller then.
    void attachPorts(ZonePorts);
    bool hasPorts() const;

    // Walks the places now (a layout saved meanwhile shows up).
    std::vector<SpeakerLayout> layouts() const;
    const LayoutPlaces& layoutPlaces() const { return places; }
    // The folder a zone decodes with these settings: its own, else the default; none without any layout.
    juce::File layoutFor(OutputZone, const OutputSettings&) const;

    // True when every zone plays as asked; false, and problem(), when any does not.
    bool apply(const OutputSettings&);
    // The files of `layout` were replaced (the layout editor saved over it): every zone playing it gets
    // its decoder built again. True when that worked (or no zone plays it).
    bool reload(const juce::File& layout, const OutputSettings&);

    // The layout a zone plays; empty when it is silent (and for the phones).
    const SpeakerLayout& playing(OutputZone) const;
    // The ports of the zone's decoder (the phones': phones_L, phones_R).
    juce::StringArray portsOf(OutputZone) const;
    bool clientOpen(OutputZone) const;
    // The order the decks are encoded at: the highest that an output that
    // plays or its static pan asks for (3 before the first apply).
    int busOrder() const { return encodedOrder; }
    // What the last apply or reload could not do, one sentence per zone; empty when all is well.
    const juce::String& problem() const { return lastProblem; }
    // "MAIN: Default 4.1, 5 ports; BOOTH: Default 4.1, 5 ports; PHONES: 2 ports, none"
    juce::String summary() const;
    // For the transport: "JACK" while every zone that has ports runs on its client, else "NO JACK".
    juce::String indicator() const;

    // After every change of what plays.
    std::function<void()> onChange;

private:
    struct Zone
    {
        std::shared_ptr<SpeakerDecoder> decoder;
        SpeakerLayout layout;
        ZoneTuning tuning;
        juce::StringArray openPorts; // what its client has open; empty: closed
        bool open = false;
    };

    Zone& zone(OutputZone which) { return zones[(size_t)which]; }
    const Zone& zone(OutputZone which) const { return zones[(size_t)which]; }
    bool applyZone(OutputZone, const OutputSettings&, const std::vector<SpeakerLayout>&, bool rebuild, juce::StringArray& why);
    bool openClient(OutputZone, const juce::StringArray& wanted, juce::StringArray& why);
    bool isOn(OutputZone which) const { return which == OutputZone::phones ? phonesOn : speakersOn[(size_t)which]; }
    juce::File defaultLayout(const std::vector<SpeakerLayout>&) const;
    void applyOrders(int phonesOrder);

    ZoneSink* sink;
    LayoutPlaces places;
    ZonePorts ports;
    std::array<Zone, 3> zones;
    juce::String phonesCurve;
    bool phonesOn = true;
    std::array<bool, 2> speakersOn{true, true}; // MAIN, BOOTH as the last apply had them
    int encodedOrder = ambisonic::highestOrder;
    juce::String lastProblem;
};

// Settings' tuning of a zone for its decoder: its order, weight, sub and crossover.
ZoneTuning tuningOf(const OutputSettings&, OutputZone);

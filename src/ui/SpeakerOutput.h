// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "Settings.h"
#include "SpeakerLayouts.h"

#include <functional>
#include <memory>

class SpeakerSink;
class SpeakerDecoder;

// The audio device as the output choice sees it.
struct OutputDevice
{
    std::function<int()> channels;                  // the output channels it can open; 0: none is open
    std::function<juce::String(int count)> useFirst; // plays on channels 1..count; empty when done, else why not
};

// Tunes' own JACK client for the speakers (JackSpeakers in the application, a fake in the tests): N
// output ports named as the Core names a zone's (main_sub, main_top_1, ...), each linked to a
// playback port of the graph.
struct SpeakerPorts
{
    // Opens the client with these ports (or opens it again with others) and the engine plays through
    // it, off the device; empty when it does, else why not (and the engine is back on the device).
    std::function<juce::String(const juce::StringArray& ports)> open;
    // Closes the client; the engine plays on the device again.
    std::function<void()> close;
    // The graph's playback ports, in its order, while the client is open.
    std::function<juce::StringArray()> playbackPorts;
    // Port i of the last open to peers[i] (empty: unlinked), kept while the client lives.
    std::function<void(const juce::StringArray& peers)> link;
};

// Where the preview is heard: the phones (binaural, today's two channels) or the speakers of one
// layout (its main zone through SpeakerDecoder). Either, not both. The speakers play on JACK ports
// of their own when there are (SpeakerPorts): linked as saved, or by default 1:1 onto the graph's
// first playback ports. Without them (no ports attached, or the client did not open) they play on
// the device's first channels 1:1, and the ports cannot be chosen. A choice that cannot be played (no layout, a layout that cannot be read, a device with
// fewer channels than the layout has outputs, no device open, the device refusing) changes
// nothing: what played before plays on, and problem() says why in plain words. No channel is ever
// dropped: a layout plays on all its outputs or not at all. Message thread only: the decoder is
// built and prepared here and handed to the preview (SpeakerSink::setSpeakers: the decks, or the old preview).
class SpeakerOutput
{
public:
    // `preview` null (IEM refused it): only the phones' plain sum exists, speakers are unavailable.
    SpeakerOutput(SpeakerSink*, LayoutPlaces);
    ~SpeakerOutput();

    // The application's device, once it is open; until then a speaker choice is refused.
    void attachDevice(OutputDevice);
    bool hasDevice() const;
    // The speakers' own JACK client; attached with the device.
    void attachPorts(SpeakerPorts);

    // Walks the places now (a layout saved meanwhile shows up).
    std::vector<SpeakerLayout> layouts() const;
    // Where layouts are looked for; Tunes' own are saved in places().tunes.
    const LayoutPlaces& layoutPlaces() const { return places; }

    // True when it plays so now (also when it already did); false, and problem(), when not.
    bool apply(const OutputSettings&);
    // The files of `layout` were replaced (the layout editor saved over it): when it is the one
    // playing, its decoder is built again from them and plays; otherwise nothing changes. True when
    // what plays is up to date; false, and problem(), when the new files could not be played.
    bool reload(const juce::File& layout, const OutputSettings&);
    bool speakersOn() const { return decoder != nullptr; }
    // The Booth plays on the device's channels 3-4 (phones only: the speakers take the device).
    bool boothOn() const { return !speakersOn() && phonesWidth == boothChannels; }
    // The speakers play on JACK ports of their own (not on the device's channels).
    bool ownPorts() const { return speakersOn() && onOwnPorts; }
    // Those ports, in the layout's order; empty unless ownPorts().
    juce::StringArray portNames() const;
    // The playback port each of them is linked to (empty: none); empty unless ownPorts().
    const juce::StringArray& linkedPorts() const { return peers; }
    // The graph's playback ports now; empty unless ownPorts().
    juce::StringArray playbackPorts() const;
    // Links port i to peers[i]; false, and problem(), unless ownPorts() and one peer per port.
    bool routePorts(const juce::StringArray& peers);
    // The layout playing; empty on phones.
    const SpeakerLayout& playingLayout() const { return playing; }
    // Why the last apply was refused; empty after one that worked.
    const juce::String& problem() const { return lastProblem; }
    // What plays now, one line: "Phones (binaural)", "Speakers: Default 4.1, 5 outputs on JACK ports
    // main_sub to main_top_4, 5 linked" or "Speakers: Default 4.1, 5 outputs on channels 1-5 of the
    // audio device (no JACK ports of their own: why)".
    juce::String summary() const;
    // For the transport: "PHONES" or "SPEAKERS".
    juce::String indicator() const;

    // After every change of what plays.
    std::function<void()> onChange;

private:
    bool refuse(const juce::String& why);
    bool usePhones(bool booth);
    bool setBooth(bool on);
    bool refuseBooth(const juce::String& why);
    static constexpr int phonesChannels = 2, boothChannels = 4;
    bool useSpeakers(const OutputSettings&, bool rebuild = false);
    bool playOnOwnPorts(std::shared_ptr<SpeakerDecoder>, const SpeakerLayout&, const juce::StringArray& saved);
    bool playOnDevice(std::shared_ptr<SpeakerDecoder>, const SpeakerLayout&);
    void install(std::shared_ptr<SpeakerDecoder>, const SpeakerLayout&);
    void stopSpeakers();
    bool hasPorts() const;

    SpeakerSink* preview;
    LayoutPlaces places;
    OutputDevice device;
    SpeakerPorts ports;
    std::shared_ptr<SpeakerDecoder> decoder;
    SpeakerLayout playing;
    bool onOwnPorts = false;
    int phonesWidth = phonesChannels; // what the device plays on while the phones do: 2, or 4 with the Booth
    juce::StringArray peers;
    juce::String portsProblem; // why the speakers are on the device and not on ports of their own
    juce::String lastProblem;
};

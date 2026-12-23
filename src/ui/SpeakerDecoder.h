// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "AmbisonicOrder.h"
#include "StaticPan.h"

#include <ZoneDecoder.h>

#include <juce_audio_basics/juce_audio_basics.h>

#include <memory>
#include <optional>

// How Settings tunes a zone's decoder (OUTPUT: the zone's order and decoder weight, its sub and crossover): edits of
// the layout's SimpleDecoder parameters before IEM reads them. The default leaves the layout as it is.
struct ZoneTuning
{
    std::optional<int> weights; // IEM's "weights": 0 basic, 1 maxrE, 2 inphase; none: the layout's own
    bool sub = true;            // off: swMode 0, the layout read without its sub (no sub port)
    float crossoverHz = 0.0f;   // the sub's low pass and the tops' high pass; 0: the layout's own
    // The order IEM decodes the layout's order-3 matrix at: its first (order+1)^2 channels, with that order's
    // weights and level correction (AmbisonicOrderTest).
    int order = ambisonic::highestOrder;
    // Where the stereo pair plays (StaticPan.h). Settings always says; the bare default is what a stem at its
    // home pose does.
    StaticPan staticPan = StaticPan::front;
};

// One speaker layout's main zone, decoded the way a3-core decodes it: a3::ZoneDecoder (IEM's
// SimpleDecoder with the layout's AllRAD matrix and sub crossover), its ports (sub, then tops) on
// the first channels of the output, 1:1. Beside it the static pan: what plays on speakers for
// the original, with 3D off and while no event moves a stem is the stereo sum, encoded by the tuning's
// StaticPan with the deck's bus trim, through the same decoder.
//
// Threads: load and prepare on the message thread (they allocate); bus, encodeStatic, decode and
// writeTo on the audio thread, count <= the prepared block; none of them allocates.
class SpeakerDecoder
{
public:
    static constexpr int busChannels = a3::ZoneDecoder::busChannels;

    // <directory>/main.decoder.json and main.parameters.json. Null with `error` set
    // ("<file>: <reason>") when the files or IEM refuse.
    static std::unique_ptr<SpeakerDecoder> load(const juce::File& directory, juce::String& error,
                                                const ZoneTuning& tuning = {});
    // The Booth's decoder for one layout, as a3-core decodes its booth zone: <directory>/booth.decoder.json
    // and booth.parameters.json when the layout has them (a Core variant), else its main zone (Tunes'
    // own layouts have only that one). Its ports are named booth_sub, booth_top_1 ... Null with `error`
    // set as load's.
    // A layout's zone as it is, without building a decoder: whether it has a sub and its own crossover
    // (the sub's low pass). None when the zone cannot be read.
    struct Facts
    {
        bool hasSub = false;
        float crossoverHz = 0.0f;
    };
    static std::optional<Facts> readFacts(const juce::File& directory);
    static std::optional<Facts> readBoothFacts(const juce::File& directory); // the zone loadBooth decodes
    static std::unique_ptr<SpeakerDecoder> loadBooth(const juce::File& directory, juce::String& error,
                                                     const ZoneTuning& tuning = {});
    ~SpeakerDecoder();

    void prepare(double sampleRate, int blockSize);
    int preparedBlockSize() const { return blockSize; }

    int outputs() const { return zone->ports(); }
    juce::StringArray outputNames() const; // SUB, T1, T2 ... as a3-core's streams name the outputs
    // main_sub, main_top_1 ... as a3-core names its engine's ports (a3::zonePortNames), in the same order.
    juce::StringArray portNames() const { return ports; }
    const juce::File& directory() const { return where; }
    // The zone of the layout's files it decodes: "main" or "booth".
    const juce::String& zoneName() const { return zoneRead; }

    // The order it decodes, and how many of the bus's channels that reads, from the first; the others are ignored.
    int order() const { return decodedOrder; }
    int channelsRead() const { return ambisonic::channelsOf(decodedOrder); }

    // The 16-channel 3rd-order SN3D bus the next decode reads; the caller fills it, or encodeStatic does.
    juce::AudioBuffer<float>& bus() { return busBuffer; }
    StaticPan staticPan() const { return pan; }
    // What W (and Y) are multiplied by under MONO and SIDES, so that a mono signal (left = right) has the power
    // over the tops that it has at the front: from this decoder's own matrix. 1 for FRONT.
    float staticGain() const { return levelMatch; }
    // The stereo pair by the static pan, times the bus trim, into the bus (replacing it): MONO fills channel 0,
    // SIDES 0 and 1, FRONT the decoder's order; every other channel is 0.
    void encodeStatic(const float* left, const float* right, int count);
    // The bus through the zone, then its ports onto out's channels 0..outputs()-1 from `startSample`;
    // out's other channels there are cleared. A port out has no channel for is not written.
    void decode(int count);
    void writeTo(juce::AudioBuffer<float>& out, int startSample, int count) const;
    // The ports onto out's channels first..first+outputs()-1 from `startSample`; no other channel is
    // touched (the Booth beside Main in one buffer). A port out has no channel for is not written.
    void writePortsTo(juce::AudioBuffer<float>& out, int firstChannel, int startSample, int count) const;

private:
    SpeakerDecoder() = default;
    // `zoneFiles`' decoder files from `directory`, its ports named as `portZone`'s.
    static std::unique_ptr<SpeakerDecoder> load(const juce::File& directory, const juce::String& zoneFiles,
                                                const juce::String& portZone, const ZoneTuning&, juce::String& error);

    std::unique_ptr<a3::ZoneDecoder> zone;
    std::unique_ptr<a3::IemNode> front; // null unless the pan is FRONT
    juce::StringArray names, ports;
    juce::File where;
    juce::String zoneRead;
    juce::AudioBuffer<float> busBuffer;
    int blockSize = 0;
    int decodedOrder = ambisonic::highestOrder;
    StaticPan pan = StaticPan::front;
    float levelMatch = 1.0f;
};

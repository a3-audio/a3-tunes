// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "AmbisonicOrder.h"
#include "Mixer.h"
#include "PhonesEq.h"
#include "ZoneLayout.h"
#include "ZoneSink.h"

#include <DeckHost.h>
#include <EventPublisher.h>
#include <Outputs.h>

#include <juce_audio_basics/juce_audio_basics.h>

#include <array>
#include <atomic>
#include <memory>
#include <vector>

class SpeakerDecoder;

// A3 Tunes' two fixed decks, A and B (a3-deck's DeckHost each), through the desk (Mixer: a channel
// per deck, MAIN, BOOTH, PHONES, the stem faders) and heard on all three outputs at once, each where
// zonelayout puts it in what this renders: MAIN and BOOTH a speaker layout each (SpeakerDecoder, as
// a3-core decodes its main and booth zones: both read the same B-format bus, the mix before MAIN; the
// level acts behind each decoder), the phones each deck's own binaural render of its main mix (with the
// headphone curve, PhonesEq). A zone without a decoder is silent; while MAIN or BOOTH stands at 0 its
// decoder rests.
// A deck with 3D off, or one playing an original (no stems), is heard as its plain stereo sum: on the
// phones as it is, on the speakers by the decoder's static pan (StaticPan.h); a switch crossfades over 10 ms. FULL
// (setEnvelopeHeld) holds every stem fully 3D; DECK lets them rest in the bed until a shot lifts them, as
// StemDeck plays.
//
// Threads: construction, load, switchSet, prepare, setZone, setPhonesEq and releaseRetired on the message thread;
// getNextAudioBlock on the audio thread, which neither allocates nor locks (the decks' players
// take their own set lock for a pointer swap only, StemDeckPlayer.h).
class DeckEngine : public juce::AudioSource, public ZoneSink
{
public:
    static constexpr int decks = 2;
    static constexpr double crossfadeSeconds = 0.01;

    // The grids and sections the decks find are kept in `analysisCacheFile` (with a "sections"
    // folder beside it); none: in a temporary folder of this engine's, removed with it.
    explicit DeckEngine(const juce::File& analysisCacheFile = {});
    ~DeckEngine() override;

    DeckHost& deck(int index) { return *hosts[(size_t)index]; }
    const DeckHost& deck(int index) const { return *hosts[(size_t)index]; }
    // Loads the deck (DeckHost::load); an error, and nothing changed, if it refuses the set.
    juce::String load(int deck, const StemSet&);
    // The ORIGINAL <-> STEMS switch of the track the deck holds (DeckHost::switchTo): nothing is loaded, the
    // deck's player changes sets at the frame that plays once the new one is decoded, crossfaded; 3D applies
    // from that block on. An error, and nothing changed, if the deck refuses the set.
    juce::String switchSet(int deck, const StemSet&);
    // Why the decks have no spatial engine (IEM refused); empty when they have one.
    const juce::String& spatialProblem() const { return problem; }

    // A deck's 3D switch (on by default); off, it is heard as its plain sum.
    void setThreeD(int deck, bool on) { threeDOn[(size_t)deck].store(on); }
    bool threeD(int deck) const { return threeDOn[(size_t)deck].load(); }
    // Whether 3D applies to what the deck holds: a spatial engine, and a set of stems.
    bool threeDApplies(int deck) const { return problem.isEmpty() && stemsLoaded[(size_t)deck].load(); }
    // FULL (true) or DECK (false) for both decks.
    void setEnvelopeHeld(bool held);
    bool envelopeHeld() const { return held; }
    bool prepared() const { return blockSize > 0; }
    // The desk between the decks and the outputs (Mixer.h): its channels, stem faders, MAIN, BOOTH.
    Mixer& mixer() { return desk; }
    const Mixer& mixer() const { return desk; }

    // MAIN's or BOOTH's decoder (null: that zone is silent), prepared here and handed to the audio thread.
    void setZone(OutputZone, std::shared_ptr<SpeakerDecoder>) override;
    // How many outputs the zone's decoder plays on; 0 without one. Any thread.
    int zoneOutputs(OutputZone) const;
    // The phones' headphone curve (IEM's name; empty: none). False for a curve IEM has no data for.
    bool setPhonesEq(const juce::String& iemName) override { return phonesEq.setCurve(iemName); }
    const juce::String& phonesCurve() const { return phonesEq.curve(); }
    // The order both decks are encoded at (the bus carries its first (order+1)^2 channels, the rest 0) and the
    // phones' own. From the next block on; a block of the phones while their filters are built is silent.
    void setOrders(int bus, int phones) override;
    // Blocks the zone's decoder ran since it was set (it rests while its level stands at 0); for tests.
    int zoneDecodes(OutputZone zone) const { return decodeCounts[zone == OutputZone::booth ? 1 : 0].load(); }
    // Frees the decoders, and the decks' played-out sets, the audio thread no longer holds.
    void releaseRetired();

    // Where a deck's spatial ports lie in what it renders here: B-format (16, 3rd order), a
    // 9-channel cue the decks never fill (nothing is cued), the phones' binaural pair. No AUX.
    static outputs::SpatialLayout tunesLayout() { return {27, 0, 16, -1, 25, false}; }

    void prepareToPlay(int samplesPerBlockExpected, double sampleRate) override;
    void releaseResources() override;
    void getNextAudioBlock(const juce::AudioSourceChannelInfo&) override;

private:
    void renderChunk(juce::AudioBuffer<float>& out, int startSample, int count);
    void applyStemControls();
    void sumPlain(int deck, const juce::AudioBuffer<float>& stemPairs, int count);
    void followSwitch(int deck);
    void fillWeights(int deck, int count);
    void splitDry(int count);
    void weighBformat(int count);
    void crossfadeBinaural(int count);
    void writePhones(juce::AudioBuffer<float>& out, int startSample, int count);
    void decodeZone(OutputZone, juce::AudioBuffer<float>& out, int startSample, int count);
    std::shared_ptr<SpeakerDecoder>& zoneSlot(OutputZone zone) { return zones[zone == OutputZone::booth ? 1 : 0]; }
    const std::shared_ptr<SpeakerDecoder>& zoneSlot(OutputZone zone) const { return zones[zone == OutputZone::booth ? 1 : 0]; }

    // In this order: the hosts' analysis jobs read the formats and report into the cache.
    juce::File ownCacheFolder; // none when the caller gave the cache's file
    juce::AudioFormatManager formats;
    AnalysisCache cache;
    juce::ThreadPool pool;
    std::array<std::unique_ptr<DeckHost>, decks> hosts;
    juce::String problem;

    Mixer desk;
    std::array<std::atomic<bool>, decks> threeDOn{};
    std::array<std::atomic<bool>, decks> stemsLoaded{};
    std::array<int, decks> switchesSeen{}; // audio thread: the players' switches taken so far
    bool held = true;

    std::array<std::shared_ptr<SpeakerDecoder>, 2> zones; // MAIN, BOOTH; std::atomic_load / std::atomic_store only
    std::vector<std::shared_ptr<SpeakerDecoder>> retired;
    std::array<std::atomic<int>, 2> decodeCounts{};
    std::atomic<int> busOrder{ambisonic::highestOrder};
    PhonesEq phonesEq;

    double sampleRate = 44100.0;
    int blockSize = 0;
    std::array<juce::AudioBuffer<float>, decks> spatial, plain, dry, weight;
    juce::AudioBuffer<float> phonesPair, zoneBus, zonePlain;
    std::array<juce::LinearSmoothedValue<float>, decks> threeDWeight;

    JUCE_DECLARE_NON_COPYABLE(DeckEngine)
};

// The sinks an EventPublisher hands an edited document to: the deck's one-shot engine.
EventPublisher::Sinks sinksFor(DeckMotion&);
// The editor's document into the deck as its track's events, so none of the last ones fires on it:
// the motion's new track, the publish, then the track the player holds (DeckMotion::trackReady).
// A publisher made for the deck (its first publish so wrapped), and a publish again after the deck
// took its own events with a reload.
std::unique_ptr<EventPublisher> publisherFor(DeckHost&, EventDocument&);
void republishInto(DeckHost&, EventPublisher&);

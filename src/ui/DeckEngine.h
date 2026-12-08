// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "Mixer.h"
#include "SpeakerSink.h"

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
// per deck, MAIN, BOOTH, the stem faders) and heard as the 3D preview was: on the phones each deck's
// own binaural render of its main mix, on speakers the decks' B-format through one layout's main
// zone (SpeakerDecoder) -- phones or speakers, not both. On the phones Main is out's first pair.
// The Booth (setBooth) is the mix before MAIN on channels of its own, as a3-core has it: with a
// decoder of its own (a booth layout) the same 16-channel B-format decoded a second time, beside the
// phones or the speakers, BOOTH behind that decoder; without one, beside the phones, Main's sum as a
// pair (from channel 2, the third, until told otherwise). While BOOTH stands at 0 its path rests.
// A deck with 3D off, or one playing an original (no stems), is heard as its
// plain stereo sum: on the phones as it is, on speakers encoded at the front (width 60); a switch
// crossfades over 10 ms. FULL (setEnvelopeHeld) holds every stem fully 3D; DECK lets them rest in
// the bed until a shot lifts them, as StemDeck plays.
//
// Threads: construction, load, prepare, setSpeakers and releaseRetired on the message thread;
// getNextAudioBlock on the audio thread, which neither allocates nor locks (the decks' players
// take their own set lock for a pointer swap only, StemDeckPlayer.h).
class DeckEngine : public juce::AudioSource, public SpeakerSink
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

    void setSpeakers(std::shared_ptr<SpeakerDecoder>) override;
    int speakerOutputs() const override;
    void setBooth(std::shared_ptr<SpeakerDecoder>, int firstChannel) override;
    int boothOutputs() const override;
    // Blocks the Booth's decoder ran since it was set (it rests while BOOTH stands at 0); for tests.
    int boothDecodes() const { return boothDecodeCount.load(); }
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
    void fillWeights(int deck, int count);
    struct BoothRoute
    {
        std::shared_ptr<SpeakerDecoder> decoder; // null: Main's sum as a pair, on the phones
        int firstChannel = -1;                   // in out; < 0: no Booth
    };
    void mixPhones(const BoothRoute*, juce::AudioBuffer<float>& out, int startSample, int count);
    void mixSpeakers(SpeakerDecoder&, const BoothRoute*, juce::AudioBuffer<float>& out, int startSample, int count);
    void splitDry(int count);
    void weighBformat(int count);
    void decodeBooth(const BoothRoute&, juce::AudioBuffer<float>& out, int startSample, int count);
    bool boothDecodes(const BoothRoute*) const;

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
    bool held = true;

    std::shared_ptr<SpeakerDecoder> speakers; // std::atomic_load / std::atomic_store only
    std::vector<std::shared_ptr<SpeakerDecoder>> retired;
    // The Booth's sum from the third channel on until told otherwise: the Booth before it had a decoder.
    std::shared_ptr<BoothRoute> booth = std::make_shared<BoothRoute>(BoothRoute{nullptr, 2}); // atomic_load/store only
    std::vector<std::shared_ptr<BoothRoute>> retiredBooths;
    std::atomic<int> boothDecodeCount{0};

    double sampleRate = 44100.0;
    int blockSize = 0;
    std::array<juce::AudioBuffer<float>, decks> spatial, plain, dry, weight;
    juce::AudioBuffer<float> mix, mixBus, mainPair, boothPair, boothBus, boothPlain;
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

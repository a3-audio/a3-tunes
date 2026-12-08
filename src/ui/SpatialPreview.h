// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "PreviewMode.h"
#include "SpeakerSink.h"

#include <A3tAdapter.h>
#include <CachedGrid.h>
#include <DeckMotion.h>
#include <EventBank.h>
#include <EventPublisher.h>
#include <SpatialLaw.h>

#include <juce_audio_basics/juce_audio_basics.h>

#include <array>
#include <atomic>
#include <vector>
#include <cstdint>
#include <memory>
#include <optional>

// The 3D preview: the stems through a3-library's spatial engine (DeckSpatial, the deck's own), heard
// on its phones bus, binaural, or on speakers: the deck's main B-format through one layout's main
// zone (SpeakerDecoder, a3-core's decoder), its outputs on the output's first channels. On speakers
// the original and the 3D-off sum are the stereo pair encoded at the front, width 60, through the
// same decoder, crossfaded against the 3D render as the phones' plain sum is. The deck's shot engine (DeckMotion, a3-analysis) places each stem:
// its home is the edited document's setpos/setwidth at the playhead (a3tadapter::homeAt/widthAt over
// the tables EventPublisher builds), front, level and 60 degrees where none is in force; the
// document's shots fire as the playhead crosses them, and a press (motion()) plays one live. In
// FULL mode every stem is fully 3D at that pose, in DECK mode it rests in the steady bed and only a
// shot lifts it, as on the deck (PreviewMode.h).
//
// Threads: the tables, the shots and the grid are handed over on the message thread (built there,
// copied into triple buffers, a3-analysis' EventBank.h); presses go through DeckMotion's lock-free
// queue; prepare() runs where the audio is prepared, never beside render() or stand(); render() and
// stand() are the audio thread's and neither allocates nor locks.
class SpeakerDecoder;

class SpatialPreview : public SpeakerSink
{
public:
    static constexpr int stems = spatial::stemsPerDeck;
    using Mode = PreviewMode;

    // One stem's audio from the frame the block starts at: `frames` samples readable from each
    // pointer (a mono stem: the same pointer twice), times `gain`. A stem without audio: null.
    struct Stem
    {
        const float* left = nullptr;
        const float* right = nullptr;
        int frames = 0;
        float gain = 1.0f;
    };
    using Stems = std::array<Stem, stems>;

    // Where the player is: the track frame of the block's first sample, and how often it was moved
    // by a seek (PlaybackEngine::seekFrames), so a jump is told from playing over (EventScheduler).
    struct Playhead
    {
        juce::int64 frame = 0;
        std::uint32_t seeks = 0;
    };

    // Message thread. Null, with `error` set, when IEM refuses a node.
    static std::unique_ptr<SpatialPreview> create(juce::String& error);
    ~SpatialPreview() override;

    // Message thread: what EventPublisher hands over after every change of the document (its sinks).
    void setShots(const std::vector<stemevents::Event>&);
    void setPositions(const a3tadapter::PositionTable&);
    void setWidths(const a3tadapter::WidthTable&);
    EventPublisher::Sinks sinks();
    // Message thread: the track's grid (a3tadapter::gridFrom); none: no beat, every stem at its home.
    void setGrid(std::optional<CachedGrid::Entry>);
    // Message thread, around a new track's first publish: newTrack before it (the old track's shots,
    // positions and widths are gone, none of them fires on the new one), trackReady after it.
    void newTrack();
    void trackReady();

    // Any thread. FULL by default; a switch is heard as DeckSpatial's 10 ms gain ramp.
    void setMode(Mode m) { modeNow.store(m); }
    Mode mode() const { return modeNow.load(); }
    // The deck's shot engine: presses, length, direction and tempo (message thread), and what it
    // last played (any thread).
    DeckMotion& motion() { return shots; }
    const DeckMotion& motion() const { return shots; }

    // Message thread. Speakers instead of the phones (null: back to the phones): the decoder is
    // prepared here at the preview's rate and block (it allocates) and handed to the audio thread
    // without a lock; the one it replaces is kept until releaseRetired, so it is never freed there.
    void setSpeakers(std::shared_ptr<SpeakerDecoder>) override;
    // The outputs the speakers play on now; 0 on the phones. Any thread.
    int speakerOutputs() const override;
    // The old one-deck preview has no Booth: both are accepted and nothing is played for them.
    void setBooth(std::shared_ptr<SpeakerDecoder>, int) override {}
    int boothOutputs() const override { return 0; }
    // Message thread: frees the replaced decoders the audio thread no longer holds.
    void releaseRetired();

    // Allocates; never while render() can run. Calls of any length are cut to `blockSize`. The
    // speakers' decoder, if any, is prepared again too.
    void prepare(double sampleRate, int blockSize);
    bool prepared() const { return isPrepared.load(); } // any thread

    // Audio thread. `out` holds the plain stereo sum of these stems in channels 0 and 1 from
    // `startSample` for `numSamples`; it becomes the binaural render while `wanted`, crossfaded over
    // 10 ms when `wanted` changes. Not wanted and faded out: `out` stays as it is and the engine
    // does not run, but the shots follow the playhead (so switching on fires nothing stale).
    // On speakers, `out`'s channels become the layout's outputs (the rest cleared): the 3D render
    // while `wanted`, else the plain sum at the front, crossfaded the same way; the original (no
    // stems, not wanted) plays there too.
    void render(const Stems&, Playhead, bool wanted, juce::AudioBuffer<float>& out, int startSample,
                int numSamples);
    // Audio thread, while the player stands (paused): the shots see a standing deck, as on the deck
    // (an event's shot ends, a press waits), and nothing is rendered.
    void stand(Playhead, int numSamples);

    // What the engine was last given for each stem (azimuth, elevation, width in degrees); any thread.
    spatial::Pose poseHeard(int stem) const;
    // The stem's encoder gain where DeckSpatial's ramp is now (1: fully 3D, 0: in the bed); audio
    // thread only, for tests.
    float movingGainNow(int stem) const;
    // Mean microseconds per engine call (one call per prepared block) of each of the engine's parts
    // since resetTiming (DeckSpatial's figures); audio thread only, for the timing test.
    struct Timing
    {
        double encoders, bed, phonesDecoder;
    };
    Timing timing() const;
    void resetTiming();

private:
    SpatialPreview();
    // The shots one step on at the playhead, then the stems' poses and envelopes into the engine.
    void advanceShots(Playhead, int numSamples, bool playing);
    motionlite::Clock clockAt(Playhead, bool playing); // audio thread: takes the newest grid
    void renderChunk(const Stems&, int offset, int count);
    void runDeck(const Stems&, int offset, int count, const DeckSpatial::Outputs&);
    void renderSpeakers(SpeakerDecoder&, const Stems&, Playhead, juce::AudioBuffer<float>& out, int startSample,
                        int numSamples);

    struct Grid
    {
        bool valid = false;
        double bpm = 0.0, firstBeat = 0.0;
    };

    std::unique_ptr<DeckSpatial> engine;
    DeckMotion shots;
    DeckSpatial::Controls homes; // each stem's home where no event is in force: front, level, 60
    TripleBuffer<Grid> grid;
    std::atomic<Mode> modeNow{Mode::full};
    std::atomic<std::uint32_t> track{0}; // newTrack counts; the clock's track, against trackReady
    double sampleRate = 44100.0;
    int blockSize = 0;
    std::atomic<bool> isPrepared{false};
    juce::AudioBuffer<float> stemInput, phones, deckBus, fade;
    std::shared_ptr<SpeakerDecoder> speakers; // std::atomic_load / std::atomic_store only
    // Decoders the audio thread may still hold: kept here so the last reference is never dropped there.
    std::vector<std::shared_ptr<SpeakerDecoder>> retired;
    juce::LinearSmoothedValue<float> weight;
    std::array<std::atomic<float>, stems> heardAzimuth{}, heardElevation{}, heardWidth{};

    JUCE_DECLARE_NON_COPYABLE(SpatialPreview)
};

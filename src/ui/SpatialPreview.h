// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <A3tAdapter.h>
#include <CachedGrid.h>
#include <EventBank.h>
#include <EventPublisher.h>
#include <SpatialLaw.h>

#include <juce_audio_basics/juce_audio_basics.h>

#include <array>
#include <atomic>
#include <memory>
#include <optional>

class DeckSpatial;

// The 3D preview: the stems through a3-library's spatial engine (DeckSpatial, the deck's own), heard
// on its phones bus, binaural. Each stem's pose and width at the playhead come from the edited
// document's position and width tables (a3tadapter::homeAt/widthAt over the tables EventPublisher
// builds, as StemDeck's DeckMotion reads them), from a stem's home (front, level, 60 degrees) where no
// event is in force.
//
// Threads: the tables and the grid are handed over on the message thread (built there, copied into
// triple buffers, a3-analysis' EventBank.h); prepare() runs where the audio is prepared, never beside
// render(); render() is the audio thread's and neither allocates nor locks.
class SpatialPreview
{
public:
    static constexpr int stems = spatial::stemsPerDeck;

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

    // Message thread. Null, with `error` set, when IEM refuses a node.
    static std::unique_ptr<SpatialPreview> create(juce::String& error);
    ~SpatialPreview();

    // Message thread: what EventPublisher hands over after every change of the document (its sinks).
    void setPositions(const a3tadapter::PositionTable&);
    void setWidths(const a3tadapter::WidthTable&);
    EventPublisher::Sinks sinks();
    // Message thread: the track's grid (a3tadapter::gridFrom); none: no beat, every stem at its home.
    void setGrid(std::optional<CachedGrid::Entry>);

    // Allocates; never while render() can run. Calls of any length are cut to `blockSize`.
    void prepare(double sampleRate, int blockSize);
    bool prepared() const { return isPrepared.load(); } // any thread

    // Audio thread. `out` holds the plain stereo sum of these stems in channels 0 and 1 from
    // `startSample` for `numSamples`; it becomes the binaural render while `wanted`, crossfaded over
    // 10 ms when `wanted` changes. Not wanted and faded out: `out` stays as it is and the engine
    // does not run. `frame`: the track frame of the block's first sample, for the beat.
    void render(const Stems&, juce::int64 frame, bool wanted, juce::AudioBuffer<float>& out, int startSample,
                int numSamples);

    // What render() last gave each stem (azimuth, elevation, width in degrees); any thread.
    spatial::Pose poseHeard(int stem) const;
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
    void applyPoses(std::optional<double> beat);
    void renderChunk(const Stems&, int offset, int count);
    std::optional<double> beatAt(juce::int64 frame); // audio thread: takes the newest grid

    struct Grid
    {
        bool valid = false;
        double bpm = 0.0, firstBeat = 0.0;
    };

    std::unique_ptr<DeckSpatial> engine;
    PositionBank positions;
    WidthBank widths;
    TripleBuffer<Grid> grid;
    double sampleRate = 44100.0;
    int blockSize = 0;
    std::atomic<bool> isPrepared{false};
    juce::AudioBuffer<float> stemInput, phones;
    juce::LinearSmoothedValue<float> weight;
    std::array<std::atomic<float>, stems> heardAzimuth{}, heardElevation{}, heardWidth{};

    JUCE_DECLARE_NON_COPYABLE(SpatialPreview)
};

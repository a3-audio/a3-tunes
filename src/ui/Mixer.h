// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <ChannelStrip.h>
#include <DeckStrip.h>

#include <juce_audio_basics/juce_audio_basics.h>

#include <array>
#include <atomic>
#include <vector>

// A3 Tunes' desk: one channel per deck and the Main and Booth outputs, with Core's channel DSP
// from a3-library (DeckStrip on a deck's B-format; ChannelStrip at 3D 0 on a stereo pair, the same
// TRIM -> EQ -> DJ filter -> VOLUME laws) and Core's stage law for MAIN, BOOTH and the stem faders.
// No DSP of Tunes' own: that is the point (plan, anti-goal).
//
// Two ways through, as the decks are heard (DeckEngine):
// - mixPairs (the phones): each deck's stereo pair (its plain sum and its binaural render,
//   crossfaded by its 3D) through its channel's stereo strip; the sum is the Main pair at MAIN, and
//   the same sum at BOOTH is the Booth pair.
// - mixSpatial (the speakers): each deck's B-format through its channel's DeckStrip, so a plane wave
//   keeps its direction, and its plain pair through the stereo strip; the sums at MAIN are the bus
//   the layout decodes and the pair it encodes at the front. No Booth there (it would need a second
//   decode; phones or speakers, plan decision 2).
//
// Controls are 0..1 as on the A3 wire (StripControls, FilterControls), written from any thread and
// read on the strips' 128-frame grid. The stem faders and mutes are values only: the deck's player applies
// them before its spatial encoder (DeckEngine), so a stem's fader acts on that stem alone.
//
// Threads: prepare on the message thread (it allocates); mixPairs and mixSpatial on the audio thread,
// numSamples <= the prepared block, no allocation, no lock; the takes from one reader thread.
class Mixer
{
public:
    static constexpr int channels = 2; // one per deck
    static constexpr int stems = 4;
    static constexpr int bformatChannels = a3::DeckStrip::channels;

    struct Level
    {
        float pre = 0.0f, post = 0.0f; // peaks since the last take: after TRIM and EQ, after VOLUME
    };

    Mixer();

    a3::StripControls& channel(int deck) { return controls[(size_t)deck]; }
    const a3::StripControls& channel(int deck) const { return controls[(size_t)deck]; }
    a3::FilterControls& filter(int deck) { return filters[(size_t)deck]; }
    std::atomic<float>& stemFader(int deck, int stem) { return faders[(size_t)deck][(size_t)stem]; }
    std::atomic<bool>& stemMute(int deck, int stem) { return mutes[(size_t)deck][(size_t)stem]; }
    // The fader as the player's linear stem gain: Core's stage law, 0 dB at the top, silence at 0.
    float stemGain(int deck, int stem) const;

    std::atomic<float> main{1.0f}, booth{1.0f};

    void prepare(double sampleRate, int maxBlock);
    // pairs[d]: deck d's two channels. mainOut: two channels, written; boothOut: two or null.
    void mixPairs(const std::array<const float* const*, channels>& pairs, float* const* mainOut, float* const* boothOut,
                  int numSamples);
    // bformat[d]: deck d's 16 channels; plain[d]: its two. bus: 16 channels, plainOut: two; both written.
    void mixSpatial(const std::array<const float* const*, channels>& bformat,
                    const std::array<const float* const*, channels>& plain, float* const* bus, float* const* plainOut,
                    int numSamples);

    Level takeChannelLevel(int deck);
    float takeMainLevel();

private:
    void runStereoStrip(int deck, const float* const* pair, int numSamples);
    void notePeak(const float* const* io, int numChannels, int numSamples);

    std::array<a3::StripControls, channels> controls;
    std::array<a3::FilterControls, channels> filters;
    std::array<std::array<std::atomic<float>, stems>, channels> faders;
    std::array<std::array<std::atomic<bool>, stems>, channels> mutes{};
    std::array<a3::ChannelStrip, channels> stereoStrips;
    std::array<a3::DeckStrip, channels> deckStrips;
    std::array<bool, channels> deckStripRan{};
    juce::LinearSmoothedValue<float> mainGain, boothGain;
    juce::AudioBuffer<float> moving, steady, sum, strip16, gains;
    std::atomic<float> mainPeak{0.0f};
    int blockSize = 0;
};

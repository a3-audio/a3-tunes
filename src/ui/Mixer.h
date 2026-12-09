// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <ChannelStrip.h>
#include <DeckStrip.h>
#include <Meters.h>

#include <juce_audio_basics/juce_audio_basics.h>

#include <array>
#include <atomic>
#include <vector>

// A3 Tunes' desk: one channel per deck and the Main, Booth and phones outputs, with Core's channel DSP
// from a3-library (DeckStrip on a deck's B-format; ChannelStrip at 3D 0 on a stereo pair, the same
// TRIM -> EQ -> DJ filter -> VOLUME laws) and Core's stage law for MAIN, BOOTH, PHONES and the stem faders.
// No DSP of Tunes' own: that is the point (plan, anti-goal).
//
// Two ways through, as the decks are heard (DeckEngine):
// - mixPairs (the phones): each deck's stereo pair (its plain sum and its binaural render,
//   crossfaded by its 3D) through its channel's stereo strip; the sum at MAIN is the Main mix, and
//   the Main mix at PHONES the headphone pair (the device's first pair): PHONES sits after MAIN, the
//   level of what reaches the ears. Without a booth layout the same sum at BOOTH (before MAIN, as in
//   Core) is the Booth pair.
// - mixSpatial (the speakers): each deck's B-format through its channel's DeckStrip, so a plane wave
//   keeps its direction, and its plain pair through the stereo strip; the sums at MAIN are the bus
//   the layout decodes and the pair it encodes at the front. No phones there.
// The Booth's own decoder (a booth layout, a second decode as Core's booth zone) reads the same sums
// before MAIN (BoothBus): mixSpatial leaves them beside Main's, mixPairsWithBooth makes them beside the
// phones' pair (the B-format through the deck strips, the dry pairs through strips of the Booth's own).
// BOOTH then acts behind that decoder (boothStage), as Core's EngineZone has its stage.
//
// Output meters (a3::Meters, beat-analyzer's ballistics): MAIN after MAIN (on the speakers the larger
// of the plain pair and the bus's W, sample by sample), PHONES the headphone pair, BOOTH the Booth pair
// or the Booth decoder's outputs (the loudest, sample by sample); an output that does not play is fed
// silence, so its RMS falls.
//
// Controls are 0..1 as on the A3 wire (StripControls, FilterControls), written from any thread and
// read on the strips' 128-frame grid. The stem faders and mutes are values only: the deck's player applies
// them before its spatial encoder (DeckEngine), so a stem's fader acts on that stem alone.
//
// Threads: prepare on the message thread (it allocates); the mixes and boothStage on the audio thread,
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
    // Solo (the lanes' S): while any stem of a deck is soloed, that deck's other stems are silent; the
    // other deck is not touched. A soloed stem that is muted stays muted.
    std::atomic<bool>& stemSolo(int deck, int stem) { return solos[(size_t)deck][(size_t)stem]; }
    // What the player mutes: the stem's mute, or a solo on its deck that is not its own.
    bool stemSilenced(int deck, int stem) const;
    // The fader as the player's linear stem gain: Core's stage law, 0 dB at the top, silence at 0.
    float stemGain(int deck, int stem) const;

    std::atomic<float> main{1.0f}, booth{1.0f}, phones{1.0f}; // 0..1, Core's stage law
    // MIX (the header's pot right of PHONES): the phones between the cue (0) and the Main mix (1) by
    // Core's law (a3::laws::cueWeight / mixWeight), before PHONES. Tunes has no cue keys: the cue is
    // both decks before VOLUME. At 1, where it starts, the phones are Main at PHONES, as they were.
    std::atomic<float> phonesMix{1.0f};

    enum class Output
    {
        main,
        booth,
        phones
    };
    struct OutputLevel
    {
        float peak = 0.0f, rms = 0.0f; // the louder side's
    };

    void prepare(double sampleRate, int maxBlock);
    // pairs[d]: deck d's two channels. mainOut: the headphone pair (Main at PHONES), two channels,
    // written; boothOut: two or null.
    void mixPairs(const std::array<const float* const*, channels>& pairs, float* const* mainOut, float* const* boothOut,
                  int numSamples);
    // The Booth's own decode reads this: the decks' sum before MAIN, as the bus (16 channels) and the
    // plain pair the Booth's decoder encodes at the front; both written.
    struct BoothBus
    {
        float* const* bus;
        float* const* plain;
    };
    // bformat[d]: deck d's 16 channels; plain[d]: its two. bus: 16 channels, plainOut: two; both written.
    // `booth`: the same sums before MAIN into it too, and BOOTH's meter is left to boothStage; null: the
    // Booth does not play here and its meter falls.
    void mixSpatial(const std::array<const float* const*, channels>& bformat,
                    const std::array<const float* const*, channels>& plain, float* const* bus, float* const* plainOut,
                    int numSamples, const BoothBus* booth = nullptr);
    // The phones with the Booth's own decode: the phones' pair as mixPairs makes it (no Booth pair), and
    // the Booth's sums before MAIN as mixSpatial makes them of the decks' B-format and dry pairs, the dry
    // pairs through strips of the Booth's own. BOOTH's meter is left to boothStage.
    void mixPairsWithBooth(const std::array<const float* const*, channels>& pairs, float* const* mainOut,
                           const std::array<const float* const*, channels>& bformat,
                           const std::array<const float* const*, channels>& dry, BoothBus booth, int numSamples);
    // BOOTH (Core's stage law, its 10 ms glide) on the Booth decoder's outputs in place, behind the decoder
    // as Core's EngineZone has it; BOOTH's meter reads them (the loudest, sample by sample).
    void boothStage(float* const* ports, int numPorts, int numSamples);
    // BOOTH stands at 0 (not gliding): the Booth's path may rest, its outputs silent; its meter then
    // takes silence (meterBoothSilence).
    bool boothSilent() const;
    void meterBoothSilence(int numSamples) { meterSilence(Output::booth, numSamples); }

    Level takeChannelLevel(int deck);
    // Peak since the last take of that output (one reader), RMS now.
    OutputLevel takeOutputLevel(Output);

private:
    void runStereoStrip(int deck, const float* const* pair, int numSamples);
    void runStrip(a3::ChannelStrip&, int deck, const float* const* pair, juce::AudioBuffer<float>& into, int numSamples,
                  juce::AudioBuffer<float>* cueInto = nullptr);
    void blendCue(float* const* phonesOut, int numSamples);
    void sumDeckStrips(const std::array<const float* const*, channels>& bformat, float* const* bus, int numSamples);
    void mixMainPairs(const std::array<const float* const*, channels>& pairs, float* const* mainOut, int numSamples);
    a3::Meters& meter(Output output) { return outputMeters[(size_t)output]; }
    void meterSilence(Output, int numSamples);

    std::array<a3::StripControls, channels> controls;
    std::array<a3::FilterControls, channels> filters;
    std::array<std::array<std::atomic<float>, stems>, channels> faders;
    std::array<std::array<std::atomic<bool>, stems>, channels> mutes{};
    std::array<std::array<std::atomic<bool>, stems>, channels> solos{};
    std::array<a3::ChannelStrip, channels> stereoStrips;
    std::array<a3::ChannelStrip, channels> boothStrips; // the dry pairs of the Booth's decode on the phones
    std::array<bool, channels> boothStripRan{};
    std::array<a3::DeckStrip, channels> deckStrips;
    std::array<bool, channels> deckStripRan{};
    juce::LinearSmoothedValue<float> mainGain, boothGain, phonesGain, mixWeight, cueWeight;
    juce::AudioBuffer<float> moving, steady, movingPre, steadyPre, sum, cue, boothSum, strip16, gains, loudest;
    std::array<a3::Meters, 3> outputMeters; // by Output
    int blockSize = 0;
};

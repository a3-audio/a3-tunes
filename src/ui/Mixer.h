// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <ChannelStrip.h>
#include <DeckStrip.h>
#include <GainStage.h>
#include <Meters.h>

#include <juce_audio_basics/juce_audio_basics.h>

#include <array>
#include <atomic>
#include <vector>

// A3 Tunes' desk: one channel per deck and the Main, Booth and phones outputs, with Core's channel DSP
// from a3-library (DeckStrip on a deck's B-format; ChannelStrip at 3D 0 on a stereo pair, the same
// TRIM -> EQ -> DJ filter -> VOLUME laws), Core's stage itself for MAIN, BOOTH and PHONES (a3::GainStage:
// PurestGain and exact silence at 0) and its law for the stem faders.
// No DSP of Tunes' own: that is the point (plan, anti-goal). One law differs from Core's desk: the DJ
// filter is one knob (a3::FilterLaw::bipolar), left low-pass, centre off, right high-pass.
//
// One way through, all three outputs at once (DeckEngine), every block:
// - the phones: each deck's stereo pair (its plain sum and its binaural render, crossfaded by its 3D)
//   through its channel's stereo strip; the sum at MAIN, MIX (the cue blend), then PHONES: the headphone
//   pair. PHONES sits after MAIN, the level of what reaches the ears.
// - MAIN and BOOTH: each deck's B-format through its channel's DeckStrip, so a plane wave keeps its
//   direction, and its dry pair through strips of the zones' own; the sums, before MAIN (ZoneBus), are
//   what both zones' decoders read, as A3 Core's main and booth zones decode the same bus. MAIN and BOOTH
//   then act behind each zone's decoder (zoneStage), as Core's EngineZone has its stage.
//
// Output meters (a3::Meters, beat-analyzer's ballistics): PHONES the headphone pair, MAIN and BOOTH their
// decoder's outputs after the stage (the loudest port, sample by sample); a zone that does not play is fed
// silence (meterSilence), so its RMS falls.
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
    // The Auto-DJ's gate: a stem it holds back is silent whatever its keys say. The DJ's keys never write it and it
    // never writes theirs.
    std::atomic<bool>& stemHeldBack(int deck, int stem) { return heldBack[(size_t)deck][(size_t)stem]; }
    // The channel's headphone key: on, the channel is on the cue side of MIX, before its VOLUME. Off at the start, on no
    // channel: the cue side is silent, as on a DJ mixer. Heard in the phones only.
    std::atomic<bool>& channelCue(int deck) { return cued[(size_t)deck]; }
    // What the player mutes: the stem held back, its mute, or a solo on its deck that is not its own.
    bool stemSilenced(int deck, int stem) const;
    // The fader as the player's linear stem gain: Core's stage law, 0 dB at the top, silence at 0.
    float stemGain(int deck, int stem) const;

    std::atomic<float> main{1.0f}, booth{1.0f}, phones{1.0f}; // 0..1, Core's stage law
    // MIX (the header's pot right of PHONES): the phones between the cue (0) and the Main mix (1) by
    // Core's law (a3::laws::cueWeight / mixWeight), before PHONES. The cue is the channels whose headphone
    // key is lit (channelCue), before VOLUME. At 1, where it starts, the phones are Main at PHONES.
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
    // How many of the bus's 16 channels the decks fill, from the first (their order's); the rest are 0.
    void setBusChannels(int count) { busChannelsAsked.store(count); }
    // What both zones' decoders read: the decks' sum before MAIN, as the bus (16 channels) and the dry pair
    // the decoder encodes by its static pan.
    struct ZoneBus
    {
        float* const* bus;
        float* const* plain;
    };
    // pairs[d]: deck d's two channels; phonesOut: the headphone pair, two channels, written. bformat[d]: deck
    // d's 16 channels; dry[d]: its dry pair (the plain sum at the rest of its 3D). The zones' sums into
    // zoneBus, both written. MAIN's and BOOTH's levels for this block are read here, applied by zoneStage.
    void mixOutputs(const std::array<const float* const*, channels>& pairs, float* const* phonesOut,
                    const std::array<const float* const*, channels>& bformat,
                    const std::array<const float* const*, channels>& dry, ZoneBus zoneBus, int numSamples);
    // MAIN or BOOTH (Core's stage, at the level this block's mixOutputs read) on that zone's
    // decoder outputs in place; the zone's meter reads them (the loudest, sample by sample).
    void zoneStage(Output zone, float* const* ports, int numPorts, int numSamples);
    // MAIN or BOOTH stands at 0 (not fading): that zone's path may rest, its outputs silent; its meter then
    // takes silence (meterSilence).
    bool zoneSilent(Output zone) const;
    // An output that does not play this block: its meter falls. A zone's stage runs on, on silence, so its
    // next sound comes up as Core's stage, which never rests, would bring it. Every block, a zone gets either
    // zoneStage or this.
    void meterSilence(Output, int numSamples);

    Level takeChannelLevel(int deck);
    // Peak since the last take of that output (one reader), RMS now.
    OutputLevel takeOutputLevel(Output);

private:
    void runStrip(a3::ChannelStrip&, int deck, const float* const* pair, juce::AudioBuffer<float>& into, int numSamples,
                  juce::AudioBuffer<float>* cueInto = nullptr);
    void addCue(int deck, juce::AudioBuffer<float>& into, int numSamples);
    void blendCue(float* const* phonesOut, int numSamples);
    void sumDeckStrips(const std::array<const float* const*, channels>& bformat, float* const* bus, int numSamples);
    void mixPhonesPair(const std::array<const float* const*, channels>& pairs, float* const* phonesOut, int numSamples);
    a3::Meters& meter(Output output) { return outputMeters[(size_t)output]; }
    void setStages();
    a3::GainStage& stageOf(Output output) { return output == Output::booth ? boothStage : output == Output::phones ? phonesStage : mainStage; }

    std::array<a3::StripControls, channels> controls;
    std::array<a3::FilterControls, channels> filters;
    std::array<std::array<std::atomic<float>, stems>, channels> faders;
    std::array<std::array<std::atomic<bool>, stems>, channels> mutes{};
    std::array<std::array<std::atomic<bool>, stems>, channels> solos{};
    std::array<std::array<std::atomic<bool>, stems>, channels> heldBack{};
    std::array<std::atomic<bool>, channels> cued{};
    std::array<a3::ChannelStrip, channels> stereoStrips;
    std::array<a3::ChannelStrip, channels> zoneStrips; // the dry pairs the zones' decoders encode (StaticPan)
    std::array<a3::DeckStrip, channels> deckStrips;
    std::array<bool, channels> deckStripRan{};
    // MAIN twice, at one level: behind the main zone's decoder, and on the phones' pair (mainOnPhones).
    a3::GainStage mainStage, boothStage, phonesStage, mainOnPhones;
    juce::LinearSmoothedValue<float> mixWeight, cueWeight; // MIX: Core's linear 10 ms send ramps, not a stage
    std::array<juce::LinearSmoothedValue<float>, channels> cueGates; // the headphone keys, the same ramps
    juce::AudioBuffer<float> moving, steady, movingPre, steadyPre, sum, cue, zoneSum, strip16, weights, loudest;
    std::array<a3::Meters, 3> outputMeters; // by Output
    int blockSize = 0;
    std::atomic<int> busChannelsAsked{bformatChannels};
};

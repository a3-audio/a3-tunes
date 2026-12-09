// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "ui/Mixer.h"
#include "AllocationCounter.h"

#include <ChannelStrip.h>
#include <DeckStrip.h>
#include <Laws.h>

#include <gtest/gtest.h>

#include <juce_core/juce_core.h>

#include <array>
#include <chrono>
#include <cmath>
#include <iostream>
#include <vector>

namespace
{
constexpr double rate = 44100.0;
constexpr int block = 128;
constexpr int blocks = 2 * (int)rate / block; // two seconds: past every 10 ms ramp and the meters' windows
constexpr int frames = blocks * block;
using Planes = std::vector<std::vector<float>>;

Planes noise(int channels, std::int64_t seed, float level = 0.25f)
{
    juce::Random random(seed);
    Planes planes((size_t)channels, std::vector<float>((size_t)frames));
    for (auto& plane : planes)
        for (auto& x : plane)
            x = level * (2.0f * random.nextFloat() - 1.0f);
    return planes;
}

Planes silence(int channels) { return Planes((size_t)channels, std::vector<float>((size_t)frames, 0.0f)); }

std::vector<const float*> at(const Planes& planes, int offset)
{
    std::vector<const float*> pointers;
    for (const auto& plane : planes)
        pointers.push_back(plane.data() + offset);
    return pointers;
}

std::vector<float*> at(Planes& planes, int offset)
{
    std::vector<float*> pointers;
    for (auto& plane : planes)
        pointers.push_back(plane.data() + offset);
    return pointers;
}

double energy(const std::vector<float>& s, int from = 0)
{
    double sum = 0.0;
    for (size_t i = (size_t)from; i < s.size(); ++i)
        sum += (double)s[i] * s[i];
    return sum / (double)std::max<size_t>(1, s.size() - (size_t)from);
}

// A channel set off its defaults, every control the strip has.
void setOffDefaults(a3::StripControls& c)
{
    c.gain.store(0.8f);
    c.eqHigh.store(0.3f);
    c.eqMid.store(0.6f);
    c.eqLow.store(0.75f);
    c.volume.store(0.9f);
}

// The phones' way: each deck's pair through its channel, Main and Booth out.
struct PairRun
{
    Planes main = silence(2), booth = silence(2);
};

PairRun mixPairs(Mixer& mixer, const Planes& a, const Planes& b, bool withBooth = true)
{
    PairRun run;
    for (int at0 = 0; at0 < frames; at0 += block)
    {
        const auto pa = at(a, at0), pb = at(b, at0);
        auto mainOut = at(run.main, at0), boothOut = at(run.booth, at0);
        mixer.mixPairs({pa.data(), pb.data()}, mainOut.data(), withBooth ? boothOut.data() : nullptr, block);
    }
    return run;
}

// What a3-library's analog strip makes of a pair with these controls at 3D 0: moving + steady.
Planes libraryChannel(const a3::StripControls& controls, const Planes& in)
{
    a3::ChannelStrip strip;
    a3::FilterControls filter;
    strip.setSharedFilter(&filter);
    strip.prepare(rate, block);
    auto& c = strip.controls();
    for (auto [to, from] : {std::pair{&c.gain, &controls.gain}, {&c.volume, &controls.volume}, {&c.eqHigh, &controls.eqHigh},
                            {&c.eqMid, &controls.eqMid}, {&c.eqLow, &controls.eqLow}, {&c.filterOn, &controls.filterOn}})
        to->store(from->load());
    c.threeD.store(0.0f);
    Planes moving = silence(2), steady = silence(2), out = silence(2);
    for (int at0 = 0; at0 < frames; at0 += block)
    {
        const auto pin = at(in, at0);
        auto m = at(moving, at0), s = at(steady, at0);
        strip.process(pin.data(), m.data(), s.data(), block);
    }
    for (int side = 0; side < 2; ++side)
        for (int i = 0; i < frames; ++i)
            out[(size_t)side][(size_t)i] = moving[(size_t)side][(size_t)i] + steady[(size_t)side][(size_t)i];
    return out;
}

Planes libraryDeckStrip(const a3::StripControls& controls, const Planes& in16)
{
    a3::DeckStrip strip;
    a3::FilterControls filter;
    strip.setSharedFilter(&filter);
    strip.prepare(rate, block);
    Planes out = silence(a3::DeckStrip::channels);
    for (int at0 = 0; at0 < frames; at0 += block)
    {
        const auto pin = at(in16, at0);
        auto po = at(out, at0);
        a3::DeckTaps taps{};
        for (int ch = 0; ch < a3::DeckStrip::channels; ++ch)
            taps.postVolume[ch] = po[(size_t)ch];
        strip.process(pin.data(), taps, block, controls);
    }
    return out;
}

// The speakers' way with the Booth's own decode: Main's bus and pair (after MAIN) and the Booth's (before it).
struct SpatialRun
{
    Planes bus = silence(Mixer::bformatChannels), plain = silence(2);
    Planes boothBus = silence(Mixer::bformatChannels), boothPlain = silence(2);
};

SpatialRun mixSpatialWithBooth(Mixer& mixer, const Planes& a16, const Planes& b16, const Planes& a, const Planes& b)
{
    SpatialRun run;
    for (int at0 = 0; at0 < frames; at0 += block)
    {
        const auto pa16 = at(a16, at0), pb16 = at(b16, at0), pa = at(a, at0), pb = at(b, at0);
        auto bus = at(run.bus, at0), plain = at(run.plain, at0), boothBus = at(run.boothBus, at0),
             boothPlain = at(run.boothPlain, at0);
        const Mixer::BoothBus booth{boothBus.data(), boothPlain.data()};
        mixer.mixSpatial({pa16.data(), pb16.data()}, {pa.data(), pb.data()}, bus.data(), plain.data(), block, &booth);
    }
    return run;
}

struct MixerTest : ::testing::Test
{
    Mixer mixer;
    void SetUp() override { mixer.prepare(rate, block); }
};
} // namespace

// Review focus 5: nothing at a surprising level on first start. Unity everywhere, as the decks were
// summed before the mixer (S3); EQ flat, filter off.
TEST_F(MixerTest, StartsFlatAndAtUnity)
{
    for (int d = 0; d < Mixer::channels; ++d)
    {
        const auto& c = mixer.channel(d);
        EXPECT_EQ(c.gain.load(), 1.0f);
        EXPECT_EQ(c.volume.load(), 1.0f);
        EXPECT_EQ(c.eqHigh.load(), 0.5f);
        EXPECT_EQ(c.eqMid.load(), 0.5f);
        EXPECT_EQ(c.eqLow.load(), 0.5f);
        EXPECT_EQ(c.filterOn.load(), 0.0f);
        for (int s = 0; s < Mixer::stems; ++s)
        {
            EXPECT_EQ(mixer.stemFader(d, s).load(), 1.0f);
            EXPECT_EQ(mixer.stemGain(d, s), 1.0f) << "a stem fader at its top is 0 dB";
            EXPECT_FALSE(mixer.stemMute(d, s).load());
        }
    }
    EXPECT_EQ(mixer.main.load(), 1.0f);
    EXPECT_EQ(mixer.booth.load(), 1.0f);
    EXPECT_EQ(a3::laws::stageGain(1.0), 1.0);

    const auto a = noise(2, 1);
    const auto run = mixPairs(mixer, a, silence(2));
    for (int side = 0; side < 2; ++side)
    {
        const auto in = energy(a[(size_t)side]), out = energy(run.main[(size_t)side]);
        EXPECT_NEAR(10.0 * std::log10(out / in), 0.0, 0.1) << "within 0.1 dB of what goes in";
    }
}

// The channel is a3-library's strip, nothing of Tunes' own: bit for bit what the library renders.
TEST_F(MixerTest, AChannelIsTheLibrarysStrip)
{
    setOffDefaults(mixer.channel(0));
    const auto a = noise(2, 2);
    const auto run = mixPairs(mixer, a, silence(2));
    const auto expected = libraryChannel(mixer.channel(0), a);
    for (int side = 0; side < 2; ++side)
    {
        EXPECT_EQ(run.main[(size_t)side], expected[(size_t)side]) << "side " << side;
        EXPECT_LT(energy(run.main[(size_t)side]), 0.9 * energy(a[(size_t)side])) << "the controls act";
    }
}

TEST_F(MixerTest, TheSpatialChannelIsTheLibrarysDeckStrip)
{
    setOffDefaults(mixer.channel(1));
    const auto b = noise(Mixer::bformatChannels, 3);
    const auto none = silence(Mixer::bformatChannels);
    const auto plainNone = silence(2);
    Planes bus = silence(Mixer::bformatChannels), plain = silence(2);
    for (int at0 = 0; at0 < frames; at0 += block)
    {
        const auto pa = at(none, at0), pb = at(b, at0), qa = at(plainNone, at0), qb = at(plainNone, at0);
        auto pbus = at(bus, at0), pplain = at(plain, at0);
        mixer.mixSpatial({pa.data(), pb.data()}, {qa.data(), qb.data()}, pbus.data(), pplain.data(), block);
    }
    const auto expected = libraryDeckStrip(mixer.channel(1), b);
    for (int ch = 0; ch < Mixer::bformatChannels; ++ch)
        EXPECT_EQ(bus[(size_t)ch], expected[(size_t)ch]) << "ACN " << ch;
    for (int side = 0; side < 2; ++side)
        EXPECT_EQ(energy(plain[(size_t)side]), 0.0);
}

TEST_F(MixerTest, MainIsTheSumOfTheChannels)
{
    setOffDefaults(mixer.channel(0));
    mixer.channel(1).eqLow.store(0.2f);
    const auto a = noise(2, 4), b = noise(2, 5);
    Mixer onlyA, onlyB;
    for (auto* m : {&onlyA, &onlyB})
    {
        m->prepare(rate, block);
        for (int d = 0; d < Mixer::channels; ++d)
            for (auto [to, from] : {std::pair{&m->channel(d).gain, &mixer.channel(d).gain},
                                    {&m->channel(d).volume, &mixer.channel(d).volume},
                                    {&m->channel(d).eqHigh, &mixer.channel(d).eqHigh},
                                    {&m->channel(d).eqMid, &mixer.channel(d).eqMid},
                                    {&m->channel(d).eqLow, &mixer.channel(d).eqLow}})
                to->store(from->load());
    }
    const auto both = mixPairs(mixer, a, b), ra = mixPairs(onlyA, a, silence(2)), rb = mixPairs(onlyB, silence(2), b);
    for (int side = 0; side < 2; ++side)
        EXPECT_GT(energy(both.main[(size_t)side]), 1e-3) << "something plays";
    for (int side = 0; side < 2; ++side)
        for (int i = 0; i < frames; ++i)
            ASSERT_NEAR(both.main[(size_t)side][(size_t)i], ra.main[(size_t)side][(size_t)i] + rb.main[(size_t)side][(size_t)i],
                        1e-6f)
                << "side " << side << " frame " << i;
}

TEST_F(MixerTest, BoothIsMainAtItsOwnLevel)
{
    setOffDefaults(mixer.channel(0));
    const auto a = noise(2, 6), b = noise(2, 7);
    const auto same = mixPairs(mixer, a, b);
    for (int side = 0; side < 2; ++side)
        EXPECT_EQ(same.booth[(size_t)side], same.main[(size_t)side]) << "BOOTH at 1: bit for bit Main";

    Mixer quieter;
    quieter.prepare(rate, block);
    setOffDefaults(quieter.channel(0));
    quieter.booth.store(0.5f);
    const auto run = mixPairs(quieter, a, b);
    const auto expectedDb = 20.0 * std::log10(a3::laws::stageGain(0.5));
    for (int side = 0; side < 2; ++side)
    {
        EXPECT_EQ(run.main[(size_t)side], same.main[(size_t)side]) << "BOOTH leaves Main alone";
        const auto db = 10.0 * std::log10(energy(run.booth[(size_t)side], block * 8) / energy(run.main[(size_t)side], block * 8));
        EXPECT_NEAR(db, expectedDb, 0.05);
    }
}

// R18: a control at 0 is silence, not the -40 dB floor.
TEST_F(MixerTest, VolumeZeroOrGainZeroIsSilence)
{
    for (auto control : {&a3::StripControls::volume, &a3::StripControls::gain})
    {
        Mixer m;
        m.prepare(rate, block);
        (m.channel(0).*control).store(0.0f);
        const auto run = mixPairs(m, noise(2, 8), silence(2));
        for (int side = 0; side < 2; ++side)
            for (int i = block * 8; i < frames; ++i) // after the 10 ms fade
                ASSERT_EQ(run.main[(size_t)side][(size_t)i], 0.0f);
    }
    EXPECT_GT(energy(mixPairs(mixer, noise(2, 9), silence(2)).main[0]), 1e-3) << "at the start it plays";
    mixer.main.store(0.0f);
    const auto run = mixPairs(mixer, noise(2, 9), noise(2, 10));
    for (int side = 0; side < 2; ++side)
        for (int i = block * 8; i < frames; ++i)
            ASSERT_EQ(run.main[(size_t)side][(size_t)i], 0.0f) << "MAIN 0";
}

TEST_F(MixerTest, StemFaderZeroIsSilenceAndItsTopUnity)
{
    mixer.stemFader(0, 2).store(0.0f);
    mixer.stemFader(1, 3).store(0.5f);
    EXPECT_EQ(mixer.stemGain(0, 2), 0.0f);
    EXPECT_FLOAT_EQ(mixer.stemGain(1, 3), (float)a3::laws::stageGain(0.5));
    EXPECT_EQ(mixer.stemGain(0, 1), 1.0f);
}

// Solo (the lanes' S): while any stem of a deck is soloed, that deck's other stems are silent; the
// other deck is not touched; a soloed stem that is muted stays muted (the mute wins).
TEST_F(MixerTest, ASoloSilencesTheOtherStemsOfItsDeckOnly)
{
    const auto silenced = [this](int deck) {
        std::vector<bool> out;
        for (int s = 0; s < Mixer::stems; ++s)
            out.push_back(mixer.stemSilenced(deck, s));
        return out;
    };
    using Flags = std::vector<bool>;
    EXPECT_EQ(silenced(0), Flags({false, false, false, false})) << "nothing silent at start";
    EXPECT_FALSE(mixer.stemSolo(1, 2).load());
    mixer.stemSolo(0, 2).store(true);
    EXPECT_EQ(silenced(0), Flags({true, true, false, true}));
    EXPECT_EQ(silenced(1), Flags({false, false, false, false})) << "the other deck is not touched";
    mixer.stemSolo(0, 3).store(true);
    EXPECT_EQ(silenced(0), Flags({true, true, false, false})) << "two soloed: both heard";
    mixer.stemMute(0, 2).store(true);
    EXPECT_EQ(silenced(0), Flags({true, true, true, false})) << "a soloed stem that is muted stays muted";
    mixer.stemMute(1, 0).store(true);
    EXPECT_EQ(silenced(1), Flags({true, false, false, false})) << "a mute alone, as before";
    mixer.stemSolo(0, 2).store(false);
    mixer.stemSolo(0, 3).store(false);
    EXPECT_EQ(silenced(0), Flags({false, false, true, false})) << "no solo left: only the mute";
}

TEST_F(MixerTest, MetersReadThePlayingChannelOnly)
{
    mixPairs(mixer, noise(2, 11), silence(2));
    const auto a = mixer.takeChannelLevel(0), b = mixer.takeChannelLevel(1);
    EXPECT_GT(a.pre, 0.1f);
    EXPECT_GT(a.post, 0.1f);
    EXPECT_EQ(b.pre, 0.0f);
    EXPECT_EQ(b.post, 0.0f);
    EXPECT_GT(mixer.takeOutputLevel(Mixer::Output::main).peak, 0.1f);
    EXPECT_EQ(mixer.takeOutputLevel(Mixer::Output::main).peak, 0.0f) << "a take resets the peak";
}

// PHONES is the level of the headphone pair (the phones' Main on the device's first pair), after MAIN:
// MAIN sets the mix, PHONES what reaches the ears. The Booth takes the sum before MAIN and is not touched.
TEST_F(MixerTest, PhonesIsTheHeadphonePairsLevelAfterMain)
{
    EXPECT_EQ(mixer.phones.load(), 1.0f) << "unity at start, as MAIN and BOOTH";
    const auto a = noise(2, 20), b = noise(2, 21);
    const auto unity = mixPairs(mixer, a, b);

    Mixer quieter;
    quieter.prepare(rate, block);
    quieter.phones.store(0.5f);
    quieter.main.store(0.8f);
    const auto run = mixPairs(quieter, a, b);
    const auto expectedDb = 20.0 * std::log10(a3::laws::stageGain(0.5) * a3::laws::stageGain(0.8));
    for (int side = 0; side < 2; ++side)
    {
        const auto db = 10.0 * std::log10(energy(run.main[(size_t)side], block * 8) / energy(unity.main[(size_t)side], block * 8));
        EXPECT_NEAR(db, expectedDb, 0.05) << "PHONES and MAIN in series on the phones' pair";
        EXPECT_EQ(run.booth[(size_t)side], unity.booth[(size_t)side]) << "the Booth hears neither";
    }

    Mixer silent;
    silent.prepare(rate, block);
    silent.phones.store(0.0f);
    const auto none = mixPairs(silent, a, b);
    for (int side = 0; side < 2; ++side)
    {
        for (int i = block * 8; i < frames; ++i) // after the 10 ms fade
            ASSERT_EQ(none.main[(size_t)side][(size_t)i], 0.0f) << "PHONES 0 is silence";
        EXPECT_GT(energy(none.booth[(size_t)side]), 1e-3) << "the Booth plays on";
    }
}

// MIX (the header's pot right of PHONES) blends the phones between the cue (0) and the Main mix (1) by
// Core's law (a3::laws::cueWeight / mixWeight). Tunes has no cue keys: the cue is both decks before
// VOLUME. At 1, where it starts, the phones are Main at PHONES bit for bit, as they were.
TEST_F(MixerTest, MixBlendsThePhonesBetweenTheCueAndMainByCoresLaw)
{
    EXPECT_EQ(mixer.phonesMix.load(), 1.0f) << "the phones as they were: Main";
    const auto a = noise(2, 30), b = noise(2, 31);
    Mixer plain;
    plain.prepare(rate, block);
    const auto asBefore = mixPairs(plain, a, b);
    mixer.phonesMix.store(1.0f);
    const auto atOne = mixPairs(mixer, a, b);
    for (int side = 0; side < 2; ++side)
        EXPECT_EQ(atOne.main[(size_t)side], asBefore.main[(size_t)side]);

    // VOLUME down on both decks: Main is silent, the cue (before VOLUME) is not.
    const auto cueOnly = [&](float mix) {
        Mixer m;
        m.prepare(rate, block);
        m.channel(0).volume.store(0.0f);
        m.channel(1).volume.store(0.0f);
        m.phonesMix.store(mix);
        return mixPairs(m, a, b);
    };
    Mixer reference; // the cue at full: the same decks with VOLUME at unity
    reference.prepare(rate, block);
    const auto full = mixPairs(reference, a, b);
    const auto atZero = cueOnly(0.0f), half = cueOnly(0.5f), master = cueOnly(1.0f);
    const auto settled = block * 8; // after the 10 ms glides
    for (int side = 0; side < 2; ++side)
    {
        const auto ref = energy(full.main[(size_t)side], settled);
        EXPECT_NEAR(10.0 * std::log10(energy(atZero.main[(size_t)side], settled) / ref),
                    20.0 * std::log10(a3::laws::cueWeight(0.0)), 0.05) << "0: the cue alone, at full";
        EXPECT_NEAR(10.0 * std::log10(energy(half.main[(size_t)side], settled) / ref),
                    20.0 * std::log10(a3::laws::cueWeight(0.5)), 0.05) << "0.5: Core's equal-power point";
        for (int i = settled; i < frames; ++i)
            ASSERT_EQ(master.main[(size_t)side][(size_t)i], 0.0f) << "1: Main alone, and Main is silent";
        EXPECT_EQ(atZero.booth[(size_t)side], master.booth[(size_t)side]) << "the Booth hears none of it";
    }
}

// Each header meter reads its own path's output: MAIN after MAIN (before PHONES), PHONES the pair the
// phones get, BOOTH the Booth pair; peak since the last take, RMS now (a3::Meters).
TEST_F(MixerTest, OutputMetersReadTheirOwnPath)
{
    using Output = Mixer::Output;
    mixer.phones.store(0.0f);
    mixPairs(mixer, noise(2, 22), noise(2, 23), true);
    for (auto output : {Output::main, Output::booth, Output::phones})
        mixer.takeOutputLevel(output); // past PHONES' 10 ms glide down and the Booth's last block
    mixPairs(mixer, noise(2, 22), noise(2, 23), false);
    const auto main = mixer.takeOutputLevel(Output::main);
    EXPECT_GT(main.peak, 0.1f);
    EXPECT_GT(main.rms, 0.05f);
    EXPECT_LE(main.rms, main.peak);
    const auto phones = mixer.takeOutputLevel(Output::phones);
    EXPECT_LT(phones.peak, 1e-3f) << "PHONES 0: its meter falls, MAIN's does not";
    EXPECT_LT(phones.rms, 1e-3f);
    const auto booth = mixer.takeOutputLevel(Output::booth);
    EXPECT_EQ(booth.peak, 0.0f) << "no Booth pair: nothing to read";
    EXPECT_LT(booth.rms, 1e-3f) << "and its RMS falls, it does not stand at the last value";

    mixer.phones.store(1.0f);
    mixPairs(mixer, noise(2, 24), noise(2, 25), true);
    EXPECT_GT(mixer.takeOutputLevel(Output::phones).peak, 0.1f);
    EXPECT_GT(mixer.takeOutputLevel(Output::booth).rms, 0.05f);
    EXPECT_EQ(mixer.takeOutputLevel(Output::phones).peak, 0.0f) << "a take resets the peak";
}

// On the speakers there are no phones and no Booth: only MAIN's meter moves.
TEST_F(MixerTest, OnTheSpeakersOnlyMainIsMetered)
{
    using Output = Mixer::Output;
    const auto b16 = noise(Mixer::bformatChannels, 26);
    const auto pair = noise(2, 27);
    Planes bus = silence(Mixer::bformatChannels), plain = silence(2);
    for (int at0 = 0; at0 < frames; at0 += block)
    {
        const auto p16 = at(b16, at0), pp = at(pair, at0);
        auto pbus = at(bus, at0), pplain = at(plain, at0);
        mixer.mixSpatial({p16.data(), p16.data()}, {pp.data(), pp.data()}, pbus.data(), pplain.data(), block);
    }
    EXPECT_GT(mixer.takeOutputLevel(Output::main).peak, 0.1f);
    EXPECT_EQ(mixer.takeOutputLevel(Output::phones).peak, 0.0f);
    EXPECT_EQ(mixer.takeOutputLevel(Output::booth).peak, 0.0f);
}

// The Booth's own decode reads the decks' sum before MAIN (as Core's booth zone reads the bus, its
// BOOTH stage behind the decoder): MAIN moves Main's bus and pair, never the Booth's.
TEST_F(MixerTest, TheBoothsBusIsTheSumBeforeMain)
{
    setOffDefaults(mixer.channel(0));
    const auto a16 = noise(Mixer::bformatChannels, 30), b16 = noise(Mixer::bformatChannels, 31);
    const auto a = noise(2, 32), b = noise(2, 33);
    const auto unity = mixSpatialWithBooth(mixer, a16, b16, a, b);
    for (int ch = 0; ch < Mixer::bformatChannels; ++ch)
        EXPECT_EQ(unity.boothBus[(size_t)ch], unity.bus[(size_t)ch]) << "MAIN at its top: the same bus, ACN " << ch;
    for (int side = 0; side < 2; ++side)
    {
        EXPECT_GT(energy(unity.boothPlain[(size_t)side]), 1e-3);
        EXPECT_EQ(unity.boothPlain[(size_t)side], unity.plain[(size_t)side]) << "side " << side;
    }

    Mixer lower;
    lower.prepare(rate, block);
    setOffDefaults(lower.channel(0));
    lower.main.store(0.2f);
    lower.booth.store(0.3f); // BOOTH acts behind the decoder (boothStage), not on its bus
    const auto run = mixSpatialWithBooth(lower, a16, b16, a, b);
    for (int ch = 0; ch < Mixer::bformatChannels; ++ch)
        EXPECT_EQ(run.boothBus[(size_t)ch], unity.boothBus[(size_t)ch]) << "MAIN leaves the Booth alone, ACN " << ch;
    for (int side = 0; side < 2; ++side)
    {
        EXPECT_EQ(run.boothPlain[(size_t)side], unity.boothPlain[(size_t)side]);
        EXPECT_LT(energy(run.plain[(size_t)side], block * 8), 0.5 * energy(unity.plain[(size_t)side], block * 8))
            << "MAIN acts on Main";
    }
}

// On the phones the Booth's decode reads the same sum the speakers' way makes of the same decks: the
// B-format through the deck strips, the plain pair through strips of the Booth's own (the phones' strips
// carry the binaural pair). The phones' pair is what mixPairs makes of it.
TEST_F(MixerTest, ThePhonesBoothBusIsTheSpeakersOne)
{
    for (auto* m : {&mixer})
    {
        setOffDefaults(m->channel(1));
        m->channel(0).filterOn.store(1.0f);
    }
    Mixer speakers, phonesOnly;
    for (auto* m : {&speakers, &phonesOnly})
    {
        m->prepare(rate, block);
        setOffDefaults(m->channel(1));
        m->channel(0).filterOn.store(1.0f);
    }
    const auto a16 = noise(Mixer::bformatChannels, 34), b16 = noise(Mixer::bformatChannels, 35);
    const auto dryA = noise(2, 36), dryB = noise(2, 37), pairA = noise(2, 38), pairB = noise(2, 39);
    const auto expected = mixSpatialWithBooth(speakers, a16, b16, dryA, dryB);
    const auto phones = mixPairs(phonesOnly, pairA, pairB, false);

    Planes mainOut = silence(2), boothBus = silence(Mixer::bformatChannels), boothPlain = silence(2);
    for (int at0 = 0; at0 < frames; at0 += block)
    {
        const auto pa16 = at(a16, at0), pb16 = at(b16, at0), da = at(dryA, at0), db = at(dryB, at0),
                   pa = at(pairA, at0), pb = at(pairB, at0);
        auto m = at(mainOut, at0), bus = at(boothBus, at0), plain = at(boothPlain, at0);
        mixer.mixPairsWithBooth({pa.data(), pb.data()}, m.data(), {pa16.data(), pb16.data()}, {da.data(), db.data()},
                                {bus.data(), plain.data()}, block);
    }
    for (int ch = 0; ch < Mixer::bformatChannels; ++ch)
        EXPECT_EQ(boothBus[(size_t)ch], expected.boothBus[(size_t)ch]) << "ACN " << ch;
    for (int side = 0; side < 2; ++side)
    {
        EXPECT_EQ(boothPlain[(size_t)side], expected.boothPlain[(size_t)side]) << "side " << side;
        EXPECT_GT(energy(mainOut[(size_t)side]), 1e-3);
        EXPECT_EQ(mainOut[(size_t)side], phones.main[(size_t)side]) << "the phones as without the Booth";
    }
}

// BOOTH is Core's stage law on the Booth decoder's outputs (behind the decoder, as Core's EngineZone
// has it): exactly 1 at its top, stageGain in between after its 10 ms glide, exact silence at 0; its
// meter reads those outputs (the loudest one), not a pair of its own.
TEST_F(MixerTest, BoothIsTheStageLawOnTheDecodersOutputs)
{
    using Output = Mixer::Output;
    const auto in = noise(5, 40);
    for (const float control : {1.0f, 0.5f, 0.0f})
    {
        Mixer m;
        m.booth.store(control); // before prepare: it starts there, no glide
        m.prepare(rate, block);
        auto ports = in;
        for (int at0 = 0; at0 < frames; at0 += block)
        {
            auto p = at(ports, at0);
            m.boothStage(p.data(), (int)p.size(), block);
        }
        const auto gain = (float)a3::laws::stageGain(control);
        for (size_t c = 0; c < ports.size(); ++c)
            for (int i = 0; i < frames; ++i)
                ASSERT_EQ(ports[c][(size_t)i], in[c][(size_t)i] * gain) << "control " << control << ", port " << c;
        const auto level = m.takeOutputLevel(Output::booth);
        float loudest = 0.0f;
        for (const auto& port : ports)
            for (const auto x : port)
                loudest = std::max(loudest, std::abs(x));
        EXPECT_EQ(level.peak, loudest) << "control " << control;
    }
}

// The Booth's path rests (no strips, no decode) only while BOOTH stands at 0: not while it glides there,
// and no longer once it is raised.
TEST_F(MixerTest, TheBoothIsSilentOnlyAtRestAtZero)
{
    EXPECT_FALSE(mixer.boothSilent()) << "BOOTH starts at its top";
    mixer.booth.store(0.0f);
    EXPECT_FALSE(mixer.boothSilent()) << "it glides down first";
    Planes ports = noise(2, 41);
    for (int at0 = 0; at0 < 8 * block; at0 += block)
    {
        auto p = at(ports, at0);
        mixer.boothStage(p.data(), 2, block);
    }
    EXPECT_TRUE(mixer.boothSilent());
    mixer.booth.store(0.4f);
    EXPECT_FALSE(mixer.boothSilent()) << "raised: the path runs again, gliding up from silence";
}

TEST_F(MixerTest, NoAllocationWhileMixing)
{
    const auto a = noise(2, 12), b = noise(2, 13);
    const auto b16 = noise(Mixer::bformatChannels, 14);
    Planes mainOut = silence(2), boothOut = silence(2), bus = silence(Mixer::bformatChannels);
    const auto pa = at(a, 0), pb = at(b, 0), p16 = at(b16, 0);
    auto pm = at(mainOut, 0), pbo = at(boothOut, 0), pbus = at(bus, 0);
    Planes boothBus = silence(Mixer::bformatChannels);
    auto boothBus16 = at(boothBus, 0);
    mixer.channel(0).filterOn.store(1.0f);
    int allocated = 0;
    {
        alloccount::Scope counting;
        for (int i = 0; i < 64; ++i)
        {
            mixer.mixPairs({pa.data(), pb.data()}, pm.data(), pbo.data(), block);
            mixer.mixSpatial({p16.data(), p16.data()}, {pa.data(), pb.data()}, pbus.data(), pm.data(), block);
            const Mixer::BoothBus booth{boothBus16.data(), pbo.data()};
            mixer.mixSpatial({p16.data(), p16.data()}, {pa.data(), pb.data()}, pbus.data(), pm.data(), block, &booth);
            mixer.mixPairsWithBooth({pa.data(), pb.data()}, pm.data(), {p16.data(), p16.data()}, {pa.data(), pb.data()},
                                    booth, block);
            mixer.boothStage(pbus.data(), 7, block);
        }
        allocated = alloccount::allocations.load();
    }
    EXPECT_EQ(allocated, 0);
}

// The desk's own share of a block (slice 4 review): both channels with EQ and the filter on, the
// phones' way and the speakers' way, at 128 frames. Reported, not asserted (DeckEngineTest's block
// time is the budget check).
TEST_F(MixerTest, CostPerBlock)
{
    for (int d = 0; d < Mixer::channels; ++d)
    {
        setOffDefaults(mixer.channel(d));
        mixer.channel(d).filterOn.store(1.0f);
    }
    const auto a = noise(2, 15), b = noise(2, 16);
    const auto b16 = noise(Mixer::bformatChannels, 17);
    Planes mainOut = silence(2), boothOut = silence(2), bus = silence(Mixer::bformatChannels);
    for (const bool speakers : {false, true})
    {
        double worst = 0.0, total = 0.0;
        for (int at0 = 0; at0 < frames; at0 += block)
        {
            const auto pa = at(a, at0), pb = at(b, at0), p16 = at(b16, at0);
            auto pm = at(mainOut, at0), pbo = at(boothOut, at0), pbus = at(bus, at0);
            const auto start = std::chrono::steady_clock::now();
            if (speakers)
                mixer.mixSpatial({p16.data(), p16.data()}, {pa.data(), pb.data()}, pbus.data(), pm.data(), block);
            else
                mixer.mixPairs({pa.data(), pb.data()}, pm.data(), pbo.data(), block);
            const auto took = std::chrono::duration<double, std::micro>(std::chrono::steady_clock::now() - start).count();
            worst = std::max(worst, took);
            total += took;
        }
        std::cout << "[ desk     ] " << (speakers ? "speakers" : "phones") << " " << block << " frames: worst " << worst
                  << " us, mean " << total / blocks << " us" << std::endl;
    }
}

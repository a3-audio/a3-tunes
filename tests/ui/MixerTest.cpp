// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "ui/Mixer.h"
#include "AllocationCounter.h"

#include <ChannelStrip.h>
#include <DeckStrip.h>
#include <GainStage.h>
#include <Laws.h>

#include <gtest/gtest.h>

#include <juce_core/juce_core.h>

#include <array>
#include <chrono>
#include <cmath>
#include <functional>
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

// One run of every output: the phones' pair and the zones' bus (before MAIN) from the same decks. Decks
// not given are silent.
struct Run
{
    Planes phones = silence(2), bus = silence(Mixer::bformatChannels), plain = silence(2);
};

Run mixAll(Mixer& mixer, const Planes& a, const Planes& b, const Planes& a16 = silence(Mixer::bformatChannels),
           const Planes& b16 = silence(Mixer::bformatChannels), const Planes& dryA = silence(2),
           const Planes& dryB = silence(2))
{
    Run run;
    for (int at0 = 0; at0 < frames; at0 += block)
    {
        const auto pa = at(a, at0), pb = at(b, at0), pa16 = at(a16, at0), pb16 = at(b16, at0), da = at(dryA, at0),
                   db = at(dryB, at0);
        auto phones = at(run.phones, at0), bus = at(run.bus, at0), plain = at(run.plain, at0);
        mixer.mixOutputs({pa.data(), pb.data()}, phones.data(), {pa16.data(), pb16.data()}, {da.data(), db.data()},
                         {bus.data(), plain.data()}, block);
    }
    return run;
}

// The pairs only (the phones' way), as before the zones: the bus is silent.
Run mixPairs(Mixer& mixer, const Planes& a, const Planes& b)
{
    return mixAll(mixer, a, b);
}

// A zone's decoder outputs through its stage, block by block after each block's mix (the stage reads the
// curve that block's mixOutputs staged).
Planes stagedZone(Mixer& mixer, Mixer::Output zone, const Planes& a, const Planes& b, const Planes& ports)
{
    Planes out = ports, phones = silence(2), bus = silence(Mixer::bformatChannels), plain = silence(2);
    const auto none16 = silence(Mixer::bformatChannels), none2 = silence(2);
    for (int at0 = 0; at0 < frames; at0 += block)
    {
        const auto pa = at(a, at0), pb = at(b, at0), n16 = at(none16, at0), n2 = at(none2, at0);
        auto ph = at(phones, at0), bu = at(bus, at0), pl = at(plain, at0), po = at(out, at0);
        mixer.mixOutputs({pa.data(), pb.data()}, ph.data(), {n16.data(), n16.data()}, {n2.data(), n2.data()},
                         {bu.data(), pl.data()}, block);
        mixer.zoneStage(zone, po.data(), (int)po.size(), block);
    }
    return out;
}

void cueBoth(Mixer& mixer)
{
    for (int d = 0; d < Mixer::channels; ++d)
        mixer.channelCue(d).store(true);
}

// The phones with MIX at CUE and the desk set before it starts, so nothing glides.
Planes onTheCueSide(const std::function<void(Mixer&)>& set, const Planes& a, const Planes& b)
{
    Mixer mixer;
    mixer.phonesMix.store(0.0f);
    set(mixer);
    mixer.prepare(rate, block);
    return mixPairs(mixer, a, b).phones;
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

// What Core's stage makes of these channels, its control set before every block.
Planes libraryStage(const Planes& in, const std::function<float(int)>& controlAt)
{
    a3::GainStage stage;
    stage.prepare(rate);
    Planes out = in;
    for (int at0 = 0; at0 < frames; at0 += block)
    {
        stage.set(controlAt(at0 / block));
        auto io = at(out, at0);
        stage.process(io.data(), block, (int)io.size());
    }
    return out;
}

// Every channel at 1, so what comes out is the gain.
Planes ones(int channels) { return Planes((size_t)channels, std::vector<float>((size_t)frames, 1.0f)); }

float largestStep(const std::vector<float>& x)
{
    float worst = 0.0f;
    for (size_t i = 1; i < x.size(); ++i)
        worst = std::max(worst, std::abs(x[i] - x[i - 1]));
    return worst;
}

// The three outputs' own controls, by Output.
std::atomic<float>& levelOf(Mixer& mixer, Mixer::Output output)
{
    return output == Mixer::Output::main ? mixer.main : output == Mixer::Output::booth ? mixer.booth : mixer.phones;
}

// One block of the desk with nothing playing: it sets the stages' levels.
void deskBlock(Mixer& mixer, int numSamples = block)
{
    static const auto none2 = silence(2), none16 = silence(Mixer::bformatChannels);
    static auto phones = silence(2), bus = silence(Mixer::bformatChannels), plain = silence(2);
    const auto n2 = at(none2, 0), n16 = at(none16, 0);
    auto ph = at(phones, 0), bu = at(bus, 0), pl = at(plain, 0);
    mixer.mixOutputs({n2.data(), n2.data()}, ph.data(), {n16.data(), n16.data()}, {n2.data(), n2.data()},
                     {bu.data(), pl.data()}, numSamples);
}

// That block, then the zone's decoder outputs through its stage.
void stageBlock(Mixer& mixer, Mixer::Output zone, Planes& ports, int at0, int numSamples = block)
{
    deskBlock(mixer, numSamples);
    auto po = at(ports, at0);
    mixer.zoneStage(zone, po.data(), (int)po.size(), numSamples);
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
        EXPECT_EQ(mixer.filter(d).frequency.load(), 0.5f) << "the FILTER knob's centre: off";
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
        const auto in = energy(a[(size_t)side]), out = energy(run.phones[(size_t)side]);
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
        EXPECT_EQ(run.phones[(size_t)side], expected[(size_t)side]) << "side " << side;
        EXPECT_LT(energy(run.phones[(size_t)side]), 0.9 * energy(a[(size_t)side])) << "the controls act";
    }
}

TEST_F(MixerTest, TheSpatialChannelIsTheLibrarysDeckStrip)
{
    setOffDefaults(mixer.channel(1));
    const auto b16 = noise(Mixer::bformatChannels, 3);
    const auto run = mixAll(mixer, silence(2), silence(2), silence(Mixer::bformatChannels), b16);
    const auto expected = libraryDeckStrip(mixer.channel(1), b16);
    for (int ch = 0; ch < Mixer::bformatChannels; ++ch)
        EXPECT_EQ(run.bus[(size_t)ch], expected[(size_t)ch]) << "ACN " << ch;
    for (int side = 0; side < 2; ++side)
        EXPECT_EQ(energy(run.plain[(size_t)side]), 0.0);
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
        EXPECT_GT(energy(both.phones[(size_t)side]), 1e-3) << "something plays";
    for (int side = 0; side < 2; ++side)
        for (int i = 0; i < frames; ++i)
            ASSERT_NEAR(both.phones[(size_t)side][(size_t)i],
                        ra.phones[(size_t)side][(size_t)i] + rb.phones[(size_t)side][(size_t)i], 1e-6f)
                << "side " << side << " frame " << i;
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
                ASSERT_EQ(run.phones[(size_t)side][(size_t)i], 0.0f);
    }
    EXPECT_GT(energy(mixPairs(mixer, noise(2, 9), silence(2)).phones[0]), 1e-3) << "at the start it plays";
    mixer.main.store(0.0f);
    const auto run = mixPairs(mixer, noise(2, 9), noise(2, 10));
    for (int side = 0; side < 2; ++side)
        for (int i = block * 8; i < frames; ++i)
            ASSERT_EQ(run.phones[(size_t)side][(size_t)i], 0.0f) << "MAIN 0: the phones hear Main";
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

// The Auto-DJ's gate is a stage of its own: over the DJ's keys, and never written into them.
TEST_F(MixerTest, AStemHeldBackIsSilentAndLeavesTheDjsKeysAlone)
{
    EXPECT_FALSE(mixer.stemHeldBack(1, 2).load()) << "every gate open at start";
    mixer.stemHeldBack(1, 2).store(true);
    EXPECT_TRUE(mixer.stemSilenced(1, 2));
    EXPECT_FALSE(mixer.stemSilenced(1, 1));
    EXPECT_FALSE(mixer.stemSilenced(0, 2)) << "the other deck is not touched";
    EXPECT_FALSE(mixer.stemMute(1, 2).load());
    mixer.stemSolo(1, 2).store(true);
    EXPECT_TRUE(mixer.stemSilenced(1, 2)) << "a solo does not open it";
    EXPECT_TRUE(mixer.stemSilenced(1, 1)) << "the solo works as ever";
    mixer.stemSolo(1, 2).store(false);
    mixer.stemMute(1, 2).store(true);
    mixer.stemHeldBack(1, 2).store(false);
    EXPECT_TRUE(mixer.stemSilenced(1, 2)) << "the DJ's mute holds when the gate opens";
}

TEST_F(MixerTest, MetersReadThePlayingChannelOnly)
{
    mixPairs(mixer, noise(2, 11), silence(2));
    const auto a = mixer.takeChannelLevel(0), b = mixer.takeChannelLevel(1);
    EXPECT_GT(a.pre, 0.1f);
    EXPECT_GT(a.post, 0.1f);
    EXPECT_EQ(b.pre, 0.0f);
    EXPECT_EQ(b.post, 0.0f);
    EXPECT_GT(mixer.takeOutputLevel(Mixer::Output::phones).peak, 0.1f);
    EXPECT_EQ(mixer.takeOutputLevel(Mixer::Output::phones).peak, 0.0f) << "a take resets the peak";
}

// PHONES is the level of the headphone pair, after MAIN: MAIN sets the mix, PHONES what reaches the ears.
// The zones' bus is taken before MAIN and PHONES and is touched by neither.
TEST_F(MixerTest, PhonesIsTheHeadphonePairsLevelAfterMain)
{
    EXPECT_EQ(mixer.phones.load(), 1.0f) << "unity at start, as MAIN and BOOTH";
    const auto a = noise(2, 20), b = noise(2, 21), a16 = noise(Mixer::bformatChannels, 22);
    const auto unity = mixAll(mixer, a, b, a16, silence(Mixer::bformatChannels), a, b);

    Mixer quieter;
    quieter.prepare(rate, block);
    quieter.phones.store(0.5f);
    quieter.main.store(0.8f);
    const auto run = mixAll(quieter, a, b, a16, silence(Mixer::bformatChannels), a, b);
    const auto expectedDb = 20.0 * std::log10(a3::laws::stageGain(0.5) * a3::laws::stageGain(0.8));
    for (int side = 0; side < 2; ++side)
    {
        const auto db =
            10.0 * std::log10(energy(run.phones[(size_t)side], block * 8) / energy(unity.phones[(size_t)side], block * 8));
        EXPECT_NEAR(db, expectedDb, 0.05) << "PHONES and MAIN in series on the phones' pair";
        EXPECT_EQ(run.plain[(size_t)side], unity.plain[(size_t)side]) << "the zones' pair hears neither";
    }
    for (int ch = 0; ch < Mixer::bformatChannels; ++ch)
        EXPECT_EQ(run.bus[(size_t)ch], unity.bus[(size_t)ch]) << "the zones' bus hears neither, ACN " << ch;

    Mixer silent;
    silent.prepare(rate, block);
    silent.phones.store(0.0f);
    const auto none = mixPairs(silent, a, b);
    for (int side = 0; side < 2; ++side)
        for (int i = block * 8; i < frames; ++i) // after the 10 ms fade
            ASSERT_EQ(none.phones[(size_t)side][(size_t)i], 0.0f) << "PHONES 0 is silence";
}

// MIX (the header's pot right of PHONES) blends the phones between the cue (0) and the Main mix (1) by
// Core's law (a3::laws::cueWeight / mixWeight). The cue is the channels whose headphone key is lit, before
// VOLUME. At 1, where it starts, the phones are Main at PHONES bit for bit, whatever is lit.
TEST_F(MixerTest, MixBlendsThePhonesBetweenTheCueAndMainByCoresLaw)
{
    EXPECT_EQ(mixer.phonesMix.load(), 1.0f) << "the phones as they were: Main";
    const auto a = noise(2, 30), b = noise(2, 31);
    Mixer plain;
    plain.prepare(rate, block);
    const auto asBefore = mixPairs(plain, a, b);
    mixer.phonesMix.store(1.0f);
    cueBoth(mixer);
    const auto atOne = mixPairs(mixer, a, b);
    for (int side = 0; side < 2; ++side)
        EXPECT_EQ(atOne.phones[(size_t)side], asBefore.phones[(size_t)side]);

    // VOLUME down on both decks: Main is silent, the cue (before VOLUME) is not.
    const auto cueOnly = [&](float mix) {
        Mixer m;
        m.prepare(rate, block);
        m.channel(0).volume.store(0.0f);
        m.channel(1).volume.store(0.0f);
        m.phonesMix.store(mix);
        cueBoth(m);
        m.prepare(rate, block);
        return mixPairs(m, a, b);
    };
    Mixer reference; // the cue at full: the same decks with VOLUME at unity
    reference.prepare(rate, block);
    const auto full = mixPairs(reference, a, b);
    const auto atZero = cueOnly(0.0f), half = cueOnly(0.5f), master = cueOnly(1.0f);
    const auto settled = block * 8; // after the 10 ms glides
    for (int side = 0; side < 2; ++side)
    {
        const auto ref = energy(full.phones[(size_t)side], settled);
        EXPECT_NEAR(10.0 * std::log10(energy(atZero.phones[(size_t)side], settled) / ref),
                    20.0 * std::log10(a3::laws::cueWeight(0.0)), 0.05) << "0: the cue alone, at full";
        EXPECT_NEAR(10.0 * std::log10(energy(half.phones[(size_t)side], settled) / ref),
                    20.0 * std::log10(a3::laws::cueWeight(0.5)), 0.05) << "0.5: Core's equal-power point";
        for (int i = settled; i < frames; ++i)
            ASSERT_EQ(master.phones[(size_t)side][(size_t)i], 0.0f) << "1: Main alone, and Main is silent";
    }
}

TEST_F(MixerTest, NoChannelIsCuedAtTheStart)
{
    for (int d = 0; d < Mixer::channels; ++d)
        EXPECT_FALSE(mixer.channelCue(d).load()) << d;
}

// MIX at CUE with A's key lit: A alone, as its strip leaves it before VOLUME; B is not in it, not by a bit.
TEST_F(MixerTest, OnlyTheCuedChannelReachesTheCueSide)
{
    const auto a = noise(2, 40), b = noise(2, 41);
    for (const int cued : {0, 1})
    {
        const auto phones = onTheCueSide([cued](Mixer& m) { m.channelCue(cued).store(true); }, a, b);
        const auto alone = onTheCueSide([cued](Mixer& m) { m.channelCue(cued).store(true); }, cued == 0 ? a : silence(2),
                                        cued == 1 ? b : silence(2));
        EXPECT_EQ(phones, alone) << "deck " << cued;
        const auto expected = libraryChannel(mixer.channel(cued), cued == 0 ? a : b); // VOLUME at its top: 1
        for (size_t side = 0; side < 2; ++side)
            for (size_t i = 0; i < (size_t)frames; ++i)
                ASSERT_NEAR(phones[side][i], expected[side][i], 1e-5f) << "deck " << cued << ", " << i;
    }
}

TEST_F(MixerTest, BothChannelsCuedAreTheirSum)
{
    const auto a = noise(2, 42), b = noise(2, 43);
    const auto lit = [](int deck) { return [deck](Mixer& m) { m.channelCue(deck).store(true); }; };
    const auto both = onTheCueSide(cueBoth, a, b), onlyA = onTheCueSide(lit(0), a, b), onlyB = onTheCueSide(lit(1), a, b);
    ASSERT_GT(energy(both[0]), 1e-3);
    for (size_t side = 0; side < 2; ++side)
        for (size_t i = 0; i < (size_t)frames; ++i)
            ASSERT_NEAR(both[side][i], onlyA[side][i] + onlyB[side][i], 1e-6f) << i;
}

TEST_F(MixerTest, NoChannelCuedIsSilentOnTheCueSide)
{
    const auto a = noise(2, 44), b = noise(2, 45);
    const auto never = onTheCueSide([](Mixer&) {}, a, b);
    for (const auto& side : never)
        for (const auto x : side)
            ASSERT_EQ(x, 0.0f);

    mixer.phonesMix.store(0.0f);
    cueBoth(mixer);
    mixer.prepare(rate, block);
    ASSERT_GT(energy(mixPairs(mixer, a, b).phones[0]), 1e-3);
    for (int d = 0; d < Mixer::channels; ++d)
        mixer.channelCue(d).store(false);
    const auto switchedOff = mixPairs(mixer, a, b).phones;
    for (const auto& side : switchedOff)
        for (int i = block * 8; i < frames; ++i) // after the 10 ms glide
            ASSERT_EQ(side[(size_t)i], 0.0f) << i;
}

TEST_F(MixerTest, CueIgnoresTheVolumeFader)
{
    const auto a = noise(2, 46), none = silence(2);
    const auto up = onTheCueSide([](Mixer& m) { m.channelCue(0).store(true); }, a, none);
    const auto down = onTheCueSide(
        [](Mixer& m) {
            m.channelCue(0).store(true);
            m.channel(0).volume.store(0.0f);
        },
        a, none);
    ASSERT_GT(energy(down[0]), 1e-3);
    EXPECT_EQ(down, up);
}

// The speakers never hear the key: the zones' bus and dry pair, and the phones at MASTER, are the same blocks while it
// goes on and off.
TEST_F(MixerTest, CueLeavesMainAndBoothBitIdentical)
{
    const auto a = noise(2, 47), b = noise(2, 48), a16 = noise(Mixer::bformatChannels, 49), b16 = noise(Mixer::bformatChannels, 50);
    Mixer untouched;
    untouched.prepare(rate, block);
    const auto expected = mixAll(untouched, a, b, a16, b16, a, b);
    ::Run run; // not gtest's Test::Run
    for (int at0 = 0; at0 < frames; at0 += block)
    {
        if ((at0 / block) % 20 == 0)
            for (int d = 0; d < Mixer::channels; ++d)
                mixer.channelCue(d).store(!mixer.channelCue(d).load());
        const auto pa = at(a, at0), pb = at(b, at0), pa16 = at(a16, at0), pb16 = at(b16, at0);
        auto phones = at(run.phones, at0), bus = at(run.bus, at0), plain = at(run.plain, at0);
        mixer.mixOutputs({pa.data(), pb.data()}, phones.data(), {pa16.data(), pb16.data()}, {pa.data(), pb.data()},
                         {bus.data(), plain.data()}, block);
    }
    EXPECT_EQ(run.bus, expected.bus);
    EXPECT_EQ(run.plain, expected.plain);
    EXPECT_EQ(run.phones, expected.phones) << "MIX at MASTER";
}

// On a steady signal the key's switch is a 10 ms ramp, both ways: it takes that long, and no sample moves further than
// the ramp's own step.
TEST_F(MixerTest, CueKeyGlides)
{
    constexpr float level = 0.5f;
    const Planes steady(2, std::vector<float>((size_t)frames, level));
    mixer.phonesMix.store(0.0f);
    mixer.prepare(rate, block);
    mixPairs(mixer, steady, silence(2)); // past every other ramp and the EQ's settling
    const int ramp = (int)(rate * 0.01);
    for (const bool on : {true, false})
    {
        mixer.channelCue(0).store(on);
        const auto out = mixPairs(mixer, steady, silence(2)).phones[0];
        const auto from = on ? 0.0f : out[0], to = out.back();
        const auto way = std::abs(to - from);
        ASSERT_GT(way, 0.1f) << (on ? "on" : "off");
        int moving = 0;
        for (size_t i = 1; i < out.size(); ++i)
        {
            const auto step = std::abs(out[i] - out[i - 1]);
            ASSERT_LE(step, way / (float)ramp * 1.05f) << (on ? "on, " : "off, ") << i;
            moving += step > way / (float)ramp * 0.5f ? 1 : 0;
        }
        EXPECT_NEAR(moving, ramp, 3) << (on ? "on" : "off");
    }
}

// Each header meter reads its own output: PHONES the headphone pair, MAIN and BOOTH their zone's stage
// outputs; a zone that is not staged reads nothing, and meterSilence lets its RMS fall.
TEST_F(MixerTest, OutputMetersReadTheirOwnPath)
{
    using Output = Mixer::Output;
    mixer.phones.store(0.0f);
    const auto ports = noise(3, 23);
    stagedZone(mixer, Output::main, noise(2, 22), noise(2, 24), ports);
    for (auto output : {Output::main, Output::booth, Output::phones})
        mixer.takeOutputLevel(output); // past PHONES' 10 ms glide down
    stagedZone(mixer, Output::main, noise(2, 22), noise(2, 24), ports);
    const auto main = mixer.takeOutputLevel(Output::main);
    EXPECT_GT(main.peak, 0.1f);
    EXPECT_GT(main.rms, 0.05f);
    EXPECT_LE(main.rms, main.peak);
    const auto phones = mixer.takeOutputLevel(Output::phones);
    EXPECT_LT(phones.peak, 1e-3f) << "PHONES 0: its meter falls, MAIN's does not";
    EXPECT_LT(phones.rms, 1e-3f);
    EXPECT_EQ(mixer.takeOutputLevel(Output::booth).peak, 0.0f) << "the Booth was not staged: nothing to read";

    stagedZone(mixer, Output::booth, noise(2, 25), noise(2, 26), ports);
    EXPECT_GT(mixer.takeOutputLevel(Output::booth).rms, 0.05f);
    for (int i = 0; i < blocks; ++i)
        mixer.meterSilence(Output::booth, block);
    EXPECT_LT(mixer.takeOutputLevel(Output::booth).rms, 1e-3f) << "silence fed: its RMS falls, it does not stand";
}

// MAIN and BOOTH are Core's stage law on their zone's decoder outputs (behind the decoder, as Core's
// EngineZone has it): exactly 1 at the top, stageGain in between, exact silence at 0;
// the zone's meter reads those outputs (the loudest one). One zone's level leaves the other alone.
TEST_F(MixerTest, EachZoneIsTheStageLawOnItsDecodersOutputs)
{
    using Output = Mixer::Output;
    const auto in = noise(5, 40);
    for (const auto zone : {Output::main, Output::booth})
        for (const float control : {1.0f, 0.5f, 0.0f})
        {
            Mixer m;
            (zone == Output::main ? m.main : m.booth).store(control); // before prepare: it starts there
            (zone == Output::main ? m.booth : m.main).store(0.3f);    // the other zone's level
            m.prepare(rate, block);
            const auto ports = stagedZone(m, zone, silence(2), silence(2), in);
            const auto gain = (float)a3::laws::stageGain(control);
            for (size_t c = 0; c < ports.size(); ++c)
                for (int i = 0; i < frames; ++i)
                {
                    const auto out = ports[c][(size_t)i], expected = in[c][(size_t)i] * gain;
                    if (control == 0.5f)
                        ASSERT_NEAR(out, expected, 1e-6f) << "zone " << (int)zone << ", port " << c;
                    else
                        ASSERT_EQ(out, expected) << "zone " << (int)zone << ", control " << control << ", port " << c;
                }
            float loudest = 0.0f;
            for (const auto& port : ports)
                for (const auto x : port)
                    loudest = std::max(loudest, std::abs(x));
            EXPECT_EQ(m.takeOutputLevel(zone).peak, loudest) << "control " << control;
        }
}

// MAIN, BOOTH and PHONES are the very stage Core has (a3-library's GainStage: PurestGain and silence at 0):
// a fader moved up, down and to 0 comes out bit for bit as that stage renders it.
TEST_F(MixerTest, ASweepIsBitForBitCoresStage)
{
    using Output = Mixer::Output;
    const auto controlAt = [](int b) { return std::max(0.0f, (float)std::sin(b / 40.0)); };
    const auto in = noise(5, 50);
    for (const auto zone : {Output::main, Output::booth})
    {
        Mixer m;
        levelOf(m, zone).store(controlAt(0));
        m.prepare(rate, block);
        auto ports = in;
        for (int b = 0; b < blocks; ++b)
        {
            levelOf(m, zone).store(controlAt(b));
            stageBlock(m, zone, ports, b * block);
        }
        const auto expected = libraryStage(in, controlAt);
        for (size_t c = 0; c < in.size(); ++c)
            ASSERT_TRUE(ports[c] == expected[c]) << "zone " << (int)zone << ", port " << c;
    }

    // PHONES, with MAIN and MIX at their tops: the desk's pair before it is a run with PHONES at its top.
    const auto a = noise(2, 51), none2 = silence(2), none16 = silence(Mixer::bformatChannels);
    Mixer unity, moved;
    moved.phones.store(controlAt(0));
    unity.prepare(rate, block);
    moved.prepare(rate, block);
    const auto before = mixPairs(unity, a, none2).phones;
    auto phones = silence(2), bus = silence(Mixer::bformatChannels), plain = silence(2);
    for (int b = 0; b < blocks; ++b)
    {
        moved.phones.store(controlAt(b));
        const auto pa = at(a, b * block), n2 = at(none2, 0), n16 = at(none16, 0);
        auto ph = at(phones, b * block), bu = at(bus, 0), pl = at(plain, 0);
        moved.mixOutputs({pa.data(), n2.data()}, ph.data(), {n16.data(), n16.data()}, {n2.data(), n2.data()},
                         {bu.data(), pl.data()}, block);
    }
    const auto expected = libraryStage(before, controlAt);
    for (size_t side = 0; side < 2; ++side)
        EXPECT_TRUE(phones[side] == expected[side]) << "PHONES, side " << side;
}

// A step follows PurestGain's 128-frame grid, whatever the host's block; a jump is spread, never a click.
TEST_F(MixerTest, AStepStartsOnTheGridAndAJumpDoesNotClick)
{
    using Output = Mixer::Output;
    for (const auto zone : {Output::main, Output::booth})
    {
        Mixer m;
        m.prepare(rate, block);
        auto step = ones(1);
        for (int at0 = 0; at0 < 1000; at0 += 50)
        {
            if (at0 == 200)
                levelOf(m, zone).store(0.5f); // inside the grid's second block: heard from its third, frame 256
            stageBlock(m, zone, step, at0, 50);
        }
        for (size_t i = 0; i < 256; ++i)
            ASSERT_EQ(step[0][i], 1.0f) << "zone " << (int)zone << ", frame " << i;
        for (size_t i = 256; i < 1000; ++i)
            ASSERT_LT(step[0][i], step[0][i - 1]) << "zone " << (int)zone << ", frame " << i;

        Mixer jumping;
        jumping.prepare(rate, block);
        auto jump = ones(1);
        for (int b = 0; b < blocks; ++b)
        {
            levelOf(jumping, zone).store(b >= 50 && b < 150 ? 0.0f : 1.0f);
            stageBlock(jumping, zone, jump, b * block);
        }
        EXPECT_LT(largestStep(jump[0]), 0.005f) << "zone " << (int)zone;
        for (int i = 54 * block; i < 150 * block; ++i)
            ASSERT_EQ(jump[0][(size_t)i], 0.0f) << "zone " << (int)zone << ": silent 10 ms after the jump, frame " << i;
    }
}

// A zone at rest at 0 is not decoded (meterSilence instead of zoneStage); raised again it comes up exactly
// as Core's stage, which never rests, does.
TEST_F(MixerTest, AZoneComesBackFromItsRestAsCoresStageDoes)
{
    const auto zone = Mixer::Output::booth;
    const auto controlAt = [](int b) { return b >= 50 && b < 150 ? 0.0f : 1.0f; };
    const auto in = noise(3, 52);
    auto ports = in;
    int rested = 0;
    for (int b = 0; b < blocks; ++b)
    {
        mixer.booth.store(controlAt(b));
        if (mixer.zoneSilent(zone))
        {
            deskBlock(mixer);
            mixer.meterSilence(zone, block);
            for (auto* port : at(ports, b * block))
                std::fill(port, port + block, 0.0f); // the engine's outputs, cleared
            ++rested;
            continue;
        }
        stageBlock(mixer, zone, ports, b * block);
    }
    EXPECT_GT(rested, 90);
    const auto expected = libraryStage(in, controlAt);
    for (size_t c = 0; c < in.size(); ++c)
        ASSERT_TRUE(ports[c] == expected[c]) << "port " << c;
}

// The zones' bus is the decks' sum before MAIN, as Core's zones decode the same bus: MAIN moves the
// phones, never the bus (MAIN and BOOTH act behind the decoders).
TEST_F(MixerTest, TheZonesBusIsTheSumBeforeMain)
{
    setOffDefaults(mixer.channel(0));
    const auto a16 = noise(Mixer::bformatChannels, 30), b16 = noise(Mixer::bformatChannels, 31);
    const auto a = noise(2, 32), b = noise(2, 33);
    const auto unity = mixAll(mixer, a, b, a16, b16, a, b);
    for (int side = 0; side < 2; ++side)
        EXPECT_GT(energy(unity.plain[(size_t)side]), 1e-3);

    Mixer lower;
    lower.prepare(rate, block);
    setOffDefaults(lower.channel(0));
    lower.main.store(0.2f);
    lower.booth.store(0.3f);
    const auto run = mixAll(lower, a, b, a16, b16, a, b);
    for (int ch = 0; ch < Mixer::bformatChannels; ++ch)
        EXPECT_EQ(run.bus[(size_t)ch], unity.bus[(size_t)ch]) << "ACN " << ch;
    for (int side = 0; side < 2; ++side)
    {
        EXPECT_EQ(run.plain[(size_t)side], unity.plain[(size_t)side]);
        EXPECT_LT(energy(run.phones[(size_t)side], block * 8), 0.5 * energy(unity.phones[(size_t)side], block * 8))
            << "MAIN acts on the phones";
    }
}

// The zones' dry pair runs through strips of their own (the phones' strips carry the binaural pair), with
// the same controls: at 3D 0 a deck's dry pair is the library's strip on it, as the phones' pair is.
TEST_F(MixerTest, TheZonesDryPairIsTheLibrarysStrip)
{
    setOffDefaults(mixer.channel(0));
    const auto dry = noise(2, 36);
    const auto run = mixAll(mixer, noise(2, 37), silence(2), silence(Mixer::bformatChannels),
                            silence(Mixer::bformatChannels), dry, silence(2));
    const auto expected = libraryChannel(mixer.channel(0), dry);
    for (int side = 0; side < 2; ++side)
        EXPECT_EQ(run.plain[(size_t)side], expected[(size_t)side]) << "side " << side;
}

// A zone's path rests (no decode) only while its level stands at 0: not while it glides there, and no
// longer once it is raised. The other zone is not affected.
TEST_F(MixerTest, AZoneIsSilentOnlyAtRestAtZero)
{
    using Output = Mixer::Output;
    EXPECT_FALSE(mixer.zoneSilent(Output::booth)) << "BOOTH starts at its top";
    mixer.booth.store(0.0f);
    EXPECT_FALSE(mixer.zoneSilent(Output::booth)) << "it glides down first";
    stagedZone(mixer, Output::booth, silence(2), silence(2), noise(2, 41));
    EXPECT_TRUE(mixer.zoneSilent(Output::booth));
    EXPECT_FALSE(mixer.zoneSilent(Output::main)) << "MAIN plays on";
    mixer.booth.store(0.4f);
    EXPECT_FALSE(mixer.zoneSilent(Output::booth)) << "raised: the path runs again, gliding up from silence";
}

// One FILTER knob a channel, on every way out: left takes the highs, right the lows, the other channel stays.
TEST_F(MixerTest, TheFilterKnobIsLowPassLeftAndHighPassRight)
{
    const auto sine = [](int channels, double hz) {
        Planes planes = silence(channels);
        for (auto& plane : planes)
            for (int i = 0; i < frames; ++i)
                plane[(size_t)i] = 0.25f * (float)std::sin(juce::MathConstants<double>::twoPi * hz * i / rate);
        return planes;
    };
    const auto levelsDb = [&](double hz, float knobA, float knobB) {
        Mixer desk;
        desk.prepare(rate, block);
        desk.filter(0).frequency.store(knobA);
        desk.filter(1).frequency.store(knobB);
        const auto pair = sine(2, hz), bus = sine(Mixer::bformatChannels, hz);
        const auto run = mixAll(desk, pair, silence(2), bus, silence(Mixer::bformatChannels), pair, silence(2));
        const auto db = [&](const std::vector<float>& out) {
            return 10.0 * std::log10(energy(out, frames / 2) / energy(pair[0], frames / 2));
        };
        return std::array<double, 3>{db(run.phones[0]), db(run.bus[0]), db(run.plain[0])};
    };
    for (size_t way = 0; way < 3; ++way) // the phones, the zones' bus, the dry pair
    {
        EXPECT_LT(levelsDb(5000.0, 0.2f, 0.5f)[way], -20.0) << way;
        EXPECT_NEAR(levelsDb(60.0, 0.2f, 0.5f)[way], 0.0, 1.0) << way;
        EXPECT_LT(levelsDb(60.0, 0.8f, 0.5f)[way], -20.0) << way;
        EXPECT_NEAR(levelsDb(5000.0, 0.8f, 0.5f)[way], 0.0, 1.0) << way;
        EXPECT_NEAR(levelsDb(5000.0, 0.5f, 0.0f)[way], 0.0, 0.2) << "B's knob is B's, " << way;
    }
}

// Back in the centre a channel is bit for bit the one whose knob never moved.
TEST_F(MixerTest, TheFilterInTheCentreIsBitExact)
{
    Mixer untouched;
    untouched.prepare(rate, block);
    const auto pair = noise(2, 51), bus = noise(Mixer::bformatChannels, 52), none2 = silence(2),
               none16 = silence(Mixer::bformatChannels);
    const auto play = [&](Mixer& desk) { return mixAll(desk, pair, none2, bus, none16, pair, none2); };
    for (const float knob : {0.1f, 0.9f})
    {
        mixer.filter(0).frequency.store(knob);
        EXPECT_NE(play(mixer).phones, play(untouched).phones) << "it filters, " << knob;
        mixer.filter(0).frequency.store(0.5f);
        play(mixer);
        play(untouched);
        const auto back = play(mixer), never = play(untouched);
        EXPECT_EQ(back.phones, never.phones) << knob;
        EXPECT_EQ(back.bus, never.bus) << knob;
        EXPECT_EQ(back.plain, never.plain) << knob;
    }
}

TEST_F(MixerTest, NoAllocationWhileMixing)
{
    const auto a = noise(2, 12), b = noise(2, 13);
    const auto b16 = noise(Mixer::bformatChannels, 14);
    Planes phonesOut = silence(2), plain = silence(2), bus = silence(Mixer::bformatChannels), ports = silence(7);
    const auto pa = at(a, 0), pb = at(b, 0), p16 = at(b16, 0);
    auto pp = at(phonesOut, 0), ppl = at(plain, 0), pbus = at(bus, 0), pports = at(ports, 0);
    mixer.filter(0).frequency.store(0.2f);
    mixer.phonesMix.store(0.5f);
    cueBoth(mixer);
    int allocated = 0;
    {
        alloccount::Scope counting;
        for (int i = 0; i < 64; ++i)
        {
            mixer.mixOutputs({pa.data(), pb.data()}, pp.data(), {p16.data(), p16.data()}, {pa.data(), pb.data()},
                             {pbus.data(), ppl.data()}, block);
            mixer.zoneStage(Mixer::Output::main, pports.data(), 7, block);
            mixer.zoneStage(Mixer::Output::booth, pports.data(), 7, block);
            mixer.meterSilence(Mixer::Output::booth, block);
            mixer.filter(0).frequency.store(i % 3 == 0 ? 0.2f : i % 3 == 1 ? 0.5f : 0.8f); // sides, centre and back
            mixer.channelCue(i % 2).store(i % 4 < 2); // the headphone keys, on and off
        }
        allocated = alloccount::allocations.load();
    }
    EXPECT_EQ(allocated, 0);
}

// The desk's own share of a block: both channels with EQ and the filter on, all outputs at once, at 128
// frames. Reported, not asserted (DeckEngineTest's block time is the budget check).
TEST_F(MixerTest, CostPerBlock)
{
    for (int d = 0; d < Mixer::channels; ++d)
    {
        setOffDefaults(mixer.channel(d));
        mixer.filter(d).frequency.store(0.8f);
    }
    const auto a = noise(2, 15), b = noise(2, 16);
    const auto b16 = noise(Mixer::bformatChannels, 17);
    Planes phonesOut = silence(2), plain = silence(2), bus = silence(Mixer::bformatChannels);
    double worst = 0.0, total = 0.0;
    for (int at0 = 0; at0 < frames; at0 += block)
    {
        const auto pa = at(a, at0), pb = at(b, at0), p16 = at(b16, at0);
        auto pp = at(phonesOut, at0), ppl = at(plain, at0), pbus = at(bus, at0);
        const auto start = std::chrono::steady_clock::now();
        mixer.mixOutputs({pa.data(), pb.data()}, pp.data(), {p16.data(), p16.data()}, {pa.data(), pb.data()},
                         {pbus.data(), ppl.data()}, block);
        const auto took = std::chrono::duration<double, std::micro>(std::chrono::steady_clock::now() - start).count();
        worst = std::max(worst, took);
        total += took;
    }
    std::cout << "[ desk     ] all outputs " << block << " frames: worst " << worst << " us, mean " << total / blocks
              << " us" << std::endl;
}

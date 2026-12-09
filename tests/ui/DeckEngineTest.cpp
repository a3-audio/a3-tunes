// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "ui/DeckEngine.h"
#include "ui/DeckSets.h"
#include "ui/SpeakerDecoder.h"
#include "AllocationCounter.h"
#include "MessagePump.h"
#include "SpeakerFixtures.h"
#include "TinyA3mkv.h"

#include <gtest/gtest.h>

#include <chrono>
#include <cstdio>
#include <sys/resource.h>
#include <cmath>
#include <iostream>

namespace
{
constexpr double rate = 44100.0;
constexpr int block = 128;
using Channels = std::vector<std::vector<float>>;

// Two different sets: A has four stems, B two (so their sums differ).
struct DeckEngineTest : ::testing::Test
{
    tiny::TempDir temp;
    juce::File songA = tiny::write(temp.dir, "a", spec(4));
    juce::File songB = tiny::write(temp.dir, "b", spec(2));

    static tiny::Spec spec(int stems)
    {
        tiny::Spec s;
        s.stems = stems;
        s.seconds = 6.0;
        s.waveform = false;
        return s;
    }

    static StemSet setOf(const juce::File& file, StripMode mode = StripMode::stems)
    {
        const auto loaded = loadTrack(file);
        EXPECT_NE(loaded.track, nullptr) << loaded.error;
        return loaded.track != nullptr ? stemSetFor(*loaded.track, mode) : StemSet{};
    }

    // An engine prepared at 44.1 kHz / 128 with A in deck 0 and B in deck 1 (each when asked),
    // decoded, the ones asked for playing.
    std::unique_ptr<DeckEngine> engineWith(bool loadA, bool playA, bool loadB, bool playB, bool threeD = true,
                                           StripMode modeA = StripMode::stems)
    {
        auto engine = std::make_unique<DeckEngine>();
        EXPECT_EQ(engine->spatialProblem(), juce::String());
        engine->setThreeD(0, threeD);
        engine->setThreeD(1, threeD);
        engine->prepareToPlay(block, rate);
        if (loadA)
            EXPECT_EQ(engine->load(0, setOf(songA, modeA)), juce::String());
        if (loadB)
            EXPECT_EQ(engine->load(1, setOf(songB)), juce::String());
        EXPECT_TRUE(uitest::pumpUntil([&] {
            return (!loadA || engine->deck(0).player().isReady()) && (!loadB || engine->deck(1).player().isReady());
        }));
        if (playA)
            engine->deck(0).player().play();
        if (playB)
            engine->deck(1).player().play();
        return engine;
    }

    static Channels render(DeckEngine& engine, int blocks, int channels = 2)
    {
        Channels out((size_t)channels);
        juce::AudioBuffer<float> buffer(channels, block);
        for (int b = 0; b < blocks; ++b)
        {
            engine.getNextAudioBlock(juce::AudioSourceChannelInfo(buffer));
            for (int c = 0; c < channels; ++c)
                out[(size_t)c].insert(out[(size_t)c].end(), buffer.getReadPointer(c), buffer.getReadPointer(c) + block);
        }
        return out;
    }

    static double energy(const std::vector<float>& s)
    {
        double sum = 0.0;
        for (auto x : s)
            sum += (double)x * x;
        return sum / std::max<size_t>(1, s.size());
    }

    static float largestDifference(const std::vector<float>& a, const std::vector<float>& b)
    {
        float most = 0.0f;
        for (size_t i = 0; i < std::min(a.size(), b.size()); ++i)
            most = std::max(most, std::abs(a[i] - b[i]));
        return most;
    }

    static std::vector<float> sum(const std::vector<float>& a, const std::vector<float>& b)
    {
        std::vector<float> s(a.size());
        for (size_t i = 0; i < a.size(); ++i)
            s[i] = a[i] + b[i];
        return s;
    }

    static constexpr int halfSecond = (int)(rate / 2) / block;

    static std::shared_ptr<SpeakerDecoder> mainDecoder(const juce::String& fixture)
    {
        juce::String error;
        std::shared_ptr<SpeakerDecoder> decoder = SpeakerDecoder::load(speakerfix::layoutFixture(fixture), error);
        EXPECT_NE(decoder, nullptr) << error;
        return decoder;
    }

    static std::shared_ptr<SpeakerDecoder> boothDecoder(const juce::String& fixture)
    {
        juce::String error;
        std::shared_ptr<SpeakerDecoder> decoder = SpeakerDecoder::loadBooth(speakerfix::layoutFixture(fixture), error);
        EXPECT_NE(decoder, nullptr) << error;
        return decoder;
    }

    static std::vector<float> tail(const std::vector<float>& s) { return {s.begin() + 8 * block, s.end()}; }
};
} // namespace

TEST_F(DeckEngineTest, TwoDecksSumIntoOneBus)
{
    auto onlyA = engineWith(true, true, true, false);
    auto onlyB = engineWith(true, false, true, true);
    auto both = engineWith(true, true, true, true);
    const auto a = render(*onlyA, halfSecond), b = render(*onlyB, halfSecond), ab = render(*both, halfSecond);
    for (int side = 0; side < 2; ++side)
    {
        EXPECT_GT(energy(a[(size_t)side]), 1e-4);
        EXPECT_GT(energy(b[(size_t)side]), 1e-4);
        EXPECT_GT(largestDifference(a[(size_t)side], b[(size_t)side]), 0.01f) << "two different sets";
        EXPECT_LT(largestDifference(ab[(size_t)side], sum(a[(size_t)side], b[(size_t)side])), 1e-5f)
            << "both decks at unity: the sum";
    }
}

TEST_F(DeckEngineTest, ADeckAloneIsHeardAlone)
{
    auto loadedButStanding = engineWith(true, true, true, false);
    auto empty = engineWith(true, true, false, false);
    const auto heard = render(*loadedButStanding, halfSecond), alone = render(*empty, halfSecond);
    for (int side = 0; side < 2; ++side)
        EXPECT_LT(largestDifference(heard[(size_t)side], alone[(size_t)side]), 1e-6f)
            << "a standing deck adds nothing";
}

TEST_F(DeckEngineTest, NoAllocationWhileRendering)
{
    auto engine = engineWith(true, true, true, true);
    juce::AudioBuffer<float> buffer(2, block);
    for (int b = 0; b < 16; ++b) // the resamplers and the engines settle
        engine->getNextAudioBlock(juce::AudioSourceChannelInfo(buffer));
    int allocated = 0, freed = 0;
    {
        alloccount::Scope counting;
        for (int b = 0; b < 2 * (int)rate / block; ++b)
            engine->getNextAudioBlock(juce::AudioSourceChannelInfo(buffer));
        allocated = alloccount::allocations.load();
        freed = alloccount::deallocations.load();
    }
    EXPECT_EQ(allocated, 0);
    EXPECT_EQ(freed, 0);
}

TEST_F(DeckEngineTest, PhonesGetBinauralFromBothDecks)
{
    auto threeD = engineWith(true, true, true, true, true);
    auto plain = engineWith(true, true, true, true, false);
    const auto heard = render(*threeD, halfSecond), dry = render(*plain, halfSecond);
    EXPECT_TRUE(threeD->threeDApplies(0) && threeD->threeDApplies(1));
    for (int side = 0; side < 2; ++side)
    {
        EXPECT_GT(energy(heard[(size_t)side]), 1e-4);
        EXPECT_GT(largestDifference(heard[(size_t)side], dry[(size_t)side]), 0.01f) << "binaural, not the plain sum";
    }
}

TEST_F(DeckEngineTest, SpeakersGetTheMainLayoutFromBothDecks)
{
    constexpr int deviceChannels = 8;
    const auto layout = [] {
        juce::String error;
        std::shared_ptr<SpeakerDecoder> decoder = SpeakerDecoder::load(speakerfix::layoutFixture("default-4.1"), error);
        EXPECT_NE(decoder, nullptr) << error;
        return decoder;
    };
    auto onlyA = engineWith(true, true, true, false);
    auto onlyB = engineWith(true, false, true, true);
    auto both = engineWith(true, true, true, true);
    for (auto* engine : {onlyA.get(), onlyB.get(), both.get()})
    {
        engine->setSpeakers(layout());
        EXPECT_EQ(engine->speakerOutputs(), 5);
        EXPECT_FALSE(engine->deck(0).spatialPorts().settings().phonesDecoderOn.load()) << "speakers or phones";
    }
    const auto a = render(*onlyA, halfSecond, deviceChannels), b = render(*onlyB, halfSecond, deviceChannels),
               ab = render(*both, halfSecond, deviceChannels);
    for (int c = 0; c < 5; ++c)
    {
        EXPECT_GT(energy(ab[(size_t)c]), 1e-6) << "output " << c + 1;
        EXPECT_LT(largestDifference(ab[(size_t)c], sum(a[(size_t)c], b[(size_t)c])), 1e-4f) << "output " << c + 1;
    }
    for (int c = 5; c < deviceChannels; ++c)
        EXPECT_EQ(energy(ab[(size_t)c]), 0.0) << "channel " << c + 1;

    both->setSpeakers(nullptr);
    EXPECT_EQ(both->speakerOutputs(), 0);
    EXPECT_TRUE(both->deck(0).spatialPorts().settings().phonesDecoderOn.load()) << "back to the phones";
}

// With 3D off a deck is the plain sum of its stems, as one deck alone renders them.
TEST_F(DeckEngineTest, ThreeDOffPlaysThePlainSum)
{
    auto engine = engineWith(true, true, false, false, false);
    juce::AudioFormatManager formats;
    formats.registerBasicFormats();
    juce::ThreadPool pool;
    AnalysisCache cache{temp.dir.getChildFile("analysis.xml")};
    DeckHost reference(formats, pool, cache, DeckEngine::tunesLayout());
    ASSERT_TRUE(reference.prepare(rate, block));
    ASSERT_EQ(reference.load(setOf(songA)), juce::String());
    ASSERT_TRUE(uitest::pumpUntil([&] { return reference.player().isReady(); }));
    reference.player().play();

    const auto heard = render(*engine, halfSecond);
    Channels expected(2);
    juce::AudioBuffer<float> spatial(DeckEngine::tunesLayout().channels, block);
    for (int b = 0; b < halfSecond; ++b)
    {
        const auto& pairs = reference.render(spatial, 0, block);
        for (int side = 0; side < 2; ++side)
            for (int i = 0; i < block; ++i)
            {
                float s = 0.0f;
                for (int stem = 0; stem < StemSet::numStems; ++stem)
                    s += pairs.getSample(2 * stem + side, i);
                expected[(size_t)side].push_back(s);
            }
    }
    for (int side = 0; side < 2; ++side)
    {
        EXPECT_GT(energy(heard[(size_t)side]), 1e-4);
        EXPECT_LT(largestDifference(heard[(size_t)side], expected[(size_t)side]), 1e-6f);
    }
    pool.removeAllJobs(true, 5000);
}

TEST_F(DeckEngineTest, AnOriginalPlaysPlainOnThePhones)
{
    auto threeD = engineWith(true, true, false, false, true, StripMode::original);
    auto plain = engineWith(true, true, false, false, false, StripMode::original);
    EXPECT_FALSE(threeD->threeDApplies(0)) << "an original is no set of stems";
    const auto heard = render(*threeD, halfSecond), dry = render(*plain, halfSecond);
    for (int side = 0; side < 2; ++side)
    {
        EXPECT_GT(energy(heard[(size_t)side]), 1e-4) << "the Original plays";
        EXPECT_LT(largestDifference(heard[(size_t)side], dry[(size_t)side]), 1e-6f) << "plain, 3D or not";
    }
}

TEST_F(DeckEngineTest, FullHoldsEveryStem3d)
{
    auto engine = engineWith(true, true, false, false);
    EXPECT_TRUE(engine->envelopeHeld()) << "FULL by default, as the preview was";
    render(*engine, 8);
    for (int s = 0; s < DeckSpatial::stems; ++s)
        EXPECT_EQ(engine->deck(0).spatialPorts().deckSpatial()->movingGainNow(s), 1.0f) << "stem " << s;
    engine->setEnvelopeHeld(false);
    render(*engine, 8);
    for (int s = 0; s < DeckSpatial::stems; ++s)
        EXPECT_EQ(engine->deck(0).spatialPorts().deckSpatial()->movingGainNow(s), 0.0f) << "DECK: stem " << s;
}

// Slice 4: a stem fader at 0 takes exactly that stem out, before the spatial encoder (the player's
// stem gain): with 3D off the deck is the plain sum of the other stems.
TEST_F(DeckEngineTest, AStemFaderAtZeroTakesOutThatStemAlone)
{
    auto engine = engineWith(true, true, false, false, false);
    engine->mixer().stemFader(0, 1).store(0.0f);
    juce::AudioFormatManager formats;
    formats.registerBasicFormats();
    juce::ThreadPool pool;
    AnalysisCache cache{temp.dir.getChildFile("analysis.xml")};
    DeckHost reference(formats, pool, cache, DeckEngine::tunesLayout());
    ASSERT_TRUE(reference.prepare(rate, block));
    ASSERT_EQ(reference.load(setOf(songA)), juce::String());
    ASSERT_TRUE(uitest::pumpUntil([&] { return reference.player().isReady(); }));
    reference.player().setStemGain(1, 0.0f);
    reference.player().play();

    const auto heard = render(*engine, halfSecond);
    EXPECT_EQ(engine->deck(0).player().getStemGain(1), 0.0f);
    EXPECT_EQ(engine->deck(0).player().getStemGain(0), 1.0f);
    engine->mixer().stemMute(1, 0).store(true);
    render(*engine, 1);
    EXPECT_TRUE(engine->deck(1).player().isStemMuted(0)) << "a mute key reaches the player";
    EXPECT_FALSE(engine->deck(0).player().isStemMuted(0));
    Channels expected(2);
    juce::AudioBuffer<float> spatial(DeckEngine::tunesLayout().channels, block);
    for (int b = 0; b < halfSecond; ++b)
    {
        const auto& pairs = reference.render(spatial, 0, block);
        for (int side = 0; side < 2; ++side)
            for (int i = 0; i < block; ++i)
            {
                float s = 0.0f;
                for (int stem = 0; stem < StemSet::numStems; ++stem)
                    s += pairs.getSample(2 * stem + side, i);
                expected[(size_t)side].push_back(s);
            }
    }
    for (int side = 0; side < 2; ++side)
    {
        EXPECT_GT(energy(heard[(size_t)side]), 1e-4);
        EXPECT_LT(largestDifference(heard[(size_t)side], expected[(size_t)side]), 1e-4f);
    }
    pool.removeAllJobs(true, 5000);
}

// A solo reaches the players as the mute of the deck's other stems (their mute's own glide, no click):
// deck A with stem 1 soloed sounds as a player with stems 0, 2 and 3 muted; deck B is not touched.
TEST_F(DeckEngineTest, ASoloLeavesThatStemAloneOnItsDeck)
{
    auto engine = engineWith(true, true, false, false, false);
    engine->mixer().stemSolo(0, 1).store(true);
    juce::AudioFormatManager formats;
    formats.registerBasicFormats();
    juce::ThreadPool pool;
    AnalysisCache cache{temp.dir.getChildFile("analysis.xml")};
    DeckHost reference(formats, pool, cache, DeckEngine::tunesLayout());
    ASSERT_TRUE(reference.prepare(rate, block));
    ASSERT_EQ(reference.load(setOf(songA)), juce::String());
    ASSERT_TRUE(uitest::pumpUntil([&] { return reference.player().isReady(); }));
    for (const int stem : {0, 2, 3})
        reference.player().setStemMuted(stem, true);
    reference.player().play();

    const auto heard = render(*engine, halfSecond);
    for (int stem = 0; stem < StemSet::numStems; ++stem)
    {
        EXPECT_EQ(engine->deck(0).player().isStemMuted(stem), stem != 1) << "stem " << stem;
        EXPECT_FALSE(engine->deck(1).player().isStemMuted(stem)) << "deck B, stem " << stem;
    }
    Channels expected(2);
    juce::AudioBuffer<float> spatial(DeckEngine::tunesLayout().channels, block);
    for (int b = 0; b < halfSecond; ++b)
    {
        const auto& pairs = reference.render(spatial, 0, block);
        for (int side = 0; side < 2; ++side)
            for (int i = 0; i < block; ++i)
            {
                float s = 0.0f;
                for (int stem = 0; stem < StemSet::numStems; ++stem)
                    s += pairs.getSample(2 * stem + side, i);
                expected[(size_t)side].push_back(s);
            }
    }
    for (int side = 0; side < 2; ++side)
    {
        EXPECT_GT(energy(heard[(size_t)side]), 1e-6);
        EXPECT_LT(largestDifference(heard[(size_t)side], expected[(size_t)side]), 1e-4f);
    }
    pool.removeAllJobs(true, 5000);
}

// A channel's VOLUME at 0 leaves the other deck, alone, on the phones and on the speakers.
TEST_F(DeckEngineTest, AChannelAtZeroLeavesTheOtherDeck)
{
    for (const bool speakers : {false, true})
    {
        auto onlyB = engineWith(true, false, true, true);
        auto both = engineWith(true, true, true, true);
        both->mixer().channel(0).volume.store(0.0f);
        const int channels = speakers ? 8 : 2;
        if (speakers)
            for (auto* engine : {onlyB.get(), both.get()})
            {
                juce::String error;
                engine->setSpeakers(SpeakerDecoder::load(speakerfix::layoutFixture("default-4.1"), error));
                ASSERT_EQ(error, juce::String());
            }
        const auto b = render(*onlyB, halfSecond, channels), heard = render(*both, halfSecond, channels);
        for (int c = 0; c < (speakers ? 5 : 2); ++c)
        {
            EXPECT_GT(energy(heard[(size_t)c]), 1e-6) << "output " << c + 1;
            std::vector<float> tailHeard(heard[(size_t)c].begin() + 8 * block, heard[(size_t)c].end());
            std::vector<float> tailB(b[(size_t)c].begin() + 8 * block, b[(size_t)c].end());
            EXPECT_LT(largestDifference(tailHeard, tailB), 1e-5f) << (speakers ? "speakers" : "phones") << ", output " << c + 1;
        }
    }
}

// Booth: Main again at its own level, on the device's third and fourth channels (phones only).
TEST_F(DeckEngineTest, BoothIsMainOnTheNextPair)
{
    auto engine = engineWith(true, true, true, true);
    auto heard = render(*engine, halfSecond, 4);
    for (int side = 0; side < 2; ++side)
    {
        EXPECT_GT(energy(heard[(size_t)side]), 1e-4);
        EXPECT_EQ(heard[(size_t)side + 2], heard[(size_t)side]) << "BOOTH at 1 is Main bit for bit";
    }
    engine->mixer().booth.store(0.0f);
    heard = render(*engine, halfSecond, 4);
    for (int side = 0; side < 2; ++side)
    {
        EXPECT_GT(energy(heard[(size_t)side]), 1e-4) << "Main plays on";
        EXPECT_EQ(energy(std::vector<float>(heard[(size_t)side + 2].begin() + 8 * block, heard[(size_t)side + 2].end())), 0.0);
    }
}

// The Booth's own decoder on the speakers (a3-core's booth zone): the same mix, before MAIN, decoded for
// the booth layout on its own channels beside Main's. At BOOTH's top it is exactly what the booth layout
// played as Main at MAIN's top would be; Main is the same with or without it.
TEST_F(DeckEngineTest, OnTheSpeakersTheBoothDecodesItsOwnLayoutOnItsOwnChannels)
{
    constexpr int channels = 12; // main 1-5, Booth 6-12
    auto mainOnly = engineWith(true, true, true, true);
    auto withBooth = engineWith(true, true, true, true);
    auto boothAsMain = engineWith(true, true, true, true);
    mainOnly->setSpeakers(mainDecoder("default-4.1"));
    withBooth->setSpeakers(mainDecoder("default-4.1"));
    withBooth->setBooth(boothDecoder("booth-6.1"), 5);
    boothAsMain->setSpeakers(boothDecoder("booth-6.1"));
    EXPECT_EQ(withBooth->boothOutputs(), 7);
    EXPECT_EQ(mainOnly->boothOutputs(), 0);

    const auto main = render(*mainOnly, halfSecond, channels), both = render(*withBooth, halfSecond, channels),
               reference = render(*boothAsMain, halfSecond, channels);
    for (int c = 0; c < 5; ++c)
        EXPECT_EQ(both[(size_t)c], main[(size_t)c]) << "Main, output " << c + 1 << ", as without the Booth";
    for (int p = 0; p < 7; ++p)
    {
        EXPECT_GT(energy(both[(size_t)(5 + p)]), 1e-6) << "Booth output " << p + 1;
        EXPECT_EQ(both[(size_t)(5 + p)], reference[(size_t)p]) << "Booth output " << p + 1 << ": the booth layout's decode";
    }
}

// MAIN never reaches the Booth (it takes the mix before MAIN, as in Core); BOOTH is the Booth's own level,
// exact silence at 0, and leaves Main alone.
TEST_F(DeckEngineTest, MainAndBoothLevelsAreIndependentOnTheSpeakers)
{
    constexpr int channels = 10;
    auto unity = engineWith(true, true, true, true);
    auto mainDown = engineWith(true, true, true, true);
    auto boothDown = engineWith(true, true, true, true);
    for (auto* engine : {unity.get(), mainDown.get(), boothDown.get()})
    {
        engine->setSpeakers(mainDecoder("default-4.1"));
        engine->setBooth(boothDecoder("default-4.1"), 5);
    }
    mainDown->mixer().main.store(0.0f);
    boothDown->mixer().booth.store(0.0f);
    const auto u = render(*unity, halfSecond, channels), m = render(*mainDown, halfSecond, channels),
               b = render(*boothDown, halfSecond, channels);
    for (int c = 0; c < 5; ++c)
    {
        // MAIN stands in front of Main's decoder (unchanged here): its crossover rings out below -120 dB.
        EXPECT_LT(energy(tail(m[(size_t)c])), 1e-12) << "MAIN 0 silences Main, output " << c + 1;
        EXPECT_EQ(b[(size_t)c], u[(size_t)c]) << "BOOTH leaves Main alone, output " << c + 1;
    }
    for (int c = 5; c < channels; ++c)
    {
        EXPECT_GT(energy(u[(size_t)c]), 1e-6);
        EXPECT_EQ(m[(size_t)c], u[(size_t)c]) << "MAIN leaves the Booth alone, Booth output " << c - 4;
        EXPECT_EQ(energy(tail(b[(size_t)c])), 0.0) << "BOOTH 0 is silence, Booth output " << c - 4;
    }
}

// On the phones with a booth layout: the phones' pair as without it, and the Booth decoded for its layout
// from the decks' B-format (the same the speakers decode) on its channels.
TEST_F(DeckEngineTest, OnThePhonesTheBoothDecodesItsLayoutBesideThePair)
{
    constexpr int channels = 7; // phones 1-2, Booth 3-7
    auto phonesOnly = engineWith(true, true, true, true);
    auto withBooth = engineWith(true, true, true, true);
    auto boothAsMain = engineWith(true, true, true, true);
    phonesOnly->setBooth(nullptr, -1);
    withBooth->setBooth(boothDecoder("default-4.1"), 2);
    boothAsMain->setSpeakers(boothDecoder("default-4.1"));
    const auto phones = render(*phonesOnly, halfSecond, channels), both = render(*withBooth, halfSecond, channels),
               reference = render(*boothAsMain, halfSecond, channels);
    for (int side = 0; side < 2; ++side)
    {
        EXPECT_GT(energy(both[(size_t)side]), 1e-4);
        EXPECT_EQ(both[(size_t)side], phones[(size_t)side]) << "the phones as without the Booth";
    }
    for (int p = 0; p < 5; ++p)
    {
        EXPECT_GT(energy(both[(size_t)(2 + p)]), 1e-6) << "Booth output " << p + 1;
        EXPECT_LT(largestDifference(both[(size_t)(2 + p)], reference[(size_t)p]), 1e-6f)
            << "Booth output " << p + 1 << ": the booth layout's decode of the decks";
    }
    for (int c = 2; c < channels; ++c)
        EXPECT_EQ(energy(phones[(size_t)c]), 0.0) << "no Booth set: nothing on channel " << c + 1;
}

// The Booth's header meter reads the Booth decoder's outputs (after BOOTH), not the phones' pair.
TEST_F(DeckEngineTest, TheBoothMeterReadsTheBoothDecodersOutputs)
{
    auto engine = engineWith(true, true, true, true);
    engine->setBooth(boothDecoder("default-4.1"), 2);
    engine->mixer().phones.store(0.0f);
    const auto heard = render(*engine, halfSecond, 7);
    float loudest = 0.0f;
    for (int c = 2; c < 7; ++c)
        for (const auto x : std::vector<float>(heard[(size_t)c].end() - 4 * block, heard[(size_t)c].end()))
            loudest = std::max(loudest, std::abs(x));
    engine->mixer().takeOutputLevel(Mixer::Output::booth);
    engine->mixer().takeOutputLevel(Mixer::Output::phones); // past PHONES' glide down
    render(*engine, 4, 7);
    const auto level = engine->mixer().takeOutputLevel(Mixer::Output::booth);
    EXPECT_GT(level.peak, 0.3f * loudest);
    EXPECT_GT(level.rms, 1e-3f);
    EXPECT_LT(engine->mixer().takeOutputLevel(Mixer::Output::phones).peak, 1e-6f) << "PHONES 0: the phones' meter falls";
}

// A Booth standing at 0 rests: its strips and its decoder do not run (Booth off costs nothing), its
// channels are silent; raised again it decodes again, gliding up from silence.
TEST_F(DeckEngineTest, ABoothAtZeroRests)
{
    for (const bool speakers : {false, true})
    {
        auto engine = engineWith(true, true, true, true);
        if (speakers)
            engine->setSpeakers(mainDecoder("default-4.1"));
        engine->setBooth(boothDecoder("default-4.1"), speakers ? 5 : 2);
        const int channels = speakers ? 10 : 7;
        render(*engine, 4, channels);
        EXPECT_EQ(engine->boothDecodes(), 4) << (speakers ? "speakers" : "phones");
        engine->mixer().booth.store(0.0f);
        render(*engine, 8, channels); // its 10 ms glide down
        const auto before = engine->boothDecodes();
        const auto resting = render(*engine, 16, channels);
        EXPECT_EQ(engine->boothDecodes(), before) << "nothing decoded while BOOTH stands at 0";
        for (int c = speakers ? 5 : 2; c < channels; ++c)
            EXPECT_EQ(energy(resting[(size_t)c]), 0.0) << "channel " << c + 1;
        EXPECT_GT(energy(resting[0]), 1e-6) << "Main plays on";
        engine->mixer().booth.store(1.0f);
        const auto back = render(*engine, 8, channels);
        EXPECT_EQ(engine->boothDecodes(), before + 8);
        EXPECT_GT(energy(back[(size_t)(speakers ? 5 : 2)]), 1e-6);
    }
}

TEST_F(DeckEngineTest, NoAllocationWithTheBooth)
{
    for (const bool speakers : {false, true})
    {
        auto engine = engineWith(true, true, true, true);
        if (speakers)
            engine->setSpeakers(mainDecoder("default-4.1"));
        engine->setBooth(boothDecoder("default-4.1"), speakers ? 5 : 2);
        juce::AudioBuffer<float> buffer(speakers ? 10 : 7, block);
        for (int b = 0; b < 16; ++b)
            engine->getNextAudioBlock(juce::AudioSourceChannelInfo(buffer));
        int allocated = 0, freed = 0;
        {
            alloccount::Scope counting;
            for (int b = 0; b < (int)rate / block; ++b)
                engine->getNextAudioBlock(juce::AudioSourceChannelInfo(buffer));
            allocated = alloccount::allocations.load();
            freed = alloccount::deallocations.load();
        }
        EXPECT_EQ(allocated, 0) << (speakers ? "speakers" : "phones");
        EXPECT_EQ(freed, 0) << (speakers ? "speakers" : "phones");
    }
}

// Review Focus 1: both decks playing with key lock, a loop and live shots, at 64 and 128 frames.
// Records the worst and the mean block against the block's real time; fails only above it.
// The Booth's decoder doubles the speakers' decode: phones + Booth and speakers + Booth (Core's default booth,
// the 4.1 again, on its own channels) at 128 and 256 too.
TEST_F(DeckEngineTest, BlockTimeWithTwoDecks)
{
    enum class Way { phones, speakers, phonesBooth, speakersBooth };
    const auto wayName = [](Way way) {
        switch (way)
        {
        case Way::phones: return std::string("phones");
        case Way::speakers: return std::string("speakers");
        case Way::phonesBooth: return std::string("phones_booth");
        case Way::speakersBooth: return std::string("speakers_booth");
        }
        return std::string();
    };
    for (const int frames : {64, 128, 256})
        for (const auto way : {Way::phones, Way::speakers, Way::phonesBooth, Way::speakersBooth})
    {
        if (frames == 64 && (way == Way::phonesBooth || way == Way::speakersBooth))
            continue; // 64 is over budget without the Booth already
        const bool speakers = way == Way::speakers || way == Way::speakersBooth;
        const bool booth = way == Way::phonesBooth || way == Way::speakersBooth;
        auto engine = std::make_unique<DeckEngine>();
        engine->prepareToPlay(frames, rate);
        // Slice 4: both channels off their defaults, the DJ filter on (it always runs, on or off).
        for (int d = 0; d < DeckEngine::decks; ++d)
        {
            auto& channel = engine->mixer().channel(d);
            channel.eqLow.store(0.3f);
            channel.eqHigh.store(0.7f);
            channel.volume.store(0.9f);
            channel.filterOn.store(1.0f);
        }
        if (speakers)
        {
            juce::String error;
            engine->setSpeakers(SpeakerDecoder::load(speakerfix::layoutFixture("default-4.1"), error));
            ASSERT_EQ(error, juce::String());
        }
        if (booth)
            engine->setBooth(boothDecoder("default-4.1"), speakers ? 5 : 2);
        ASSERT_EQ(engine->load(0, setOf(songA)), juce::String());
        ASSERT_EQ(engine->load(1, setOf(songB)), juce::String());
        ASSERT_TRUE(uitest::pumpUntil([&] { return engine->deck(0).player().isReady() && engine->deck(1).player().isReady(); }));
        for (int d = 0; d < DeckEngine::decks; ++d)
        {
            auto& player = engine->deck(d).player();
            player.setKeyLock(true);
            player.setSpeed(d == 0 ? 1.04 : 0.97);
            player.setLoop(1.0, 3.0);
            player.play();
        }
        juce::AudioBuffer<float> buffer((speakers ? 5 : 2) + (booth ? 5 : 0), frames);
        const auto blocks = 4 * (int)rate / frames;
        double worst = 0.0, total = 0.0;
        for (int b = 0; b < blocks; ++b)
        {
            if (b % 200 == 0)
                for (int d = 0; d < DeckEngine::decks; ++d)
                    engine->deck(d).spatialPorts().motion().press(b / 200 % 4, motionlite::Shape::orbit, true, (std::uint64_t)b);
            const auto start = std::chrono::steady_clock::now();
            engine->getNextAudioBlock(juce::AudioSourceChannelInfo(buffer));
            const auto took = std::chrono::duration<double, std::micro>(std::chrono::steady_clock::now() - start).count();
            if (b >= 64) // the stretchers' and engines' first blocks prime them
            {
                worst = std::max(worst, took);
                total += took;
            }
        }
        if (booth)
            EXPECT_EQ(engine->boothDecodes(), blocks) << "the Booth's decoder ran every block";
        const auto budget = 1e6 * frames / rate;
        const auto mean = total / (blocks - 64);
        std::cout << "[ timing   ] " << wayName(way) << " " << frames << " frames: worst " << worst << " us, mean " << mean << " us, budget "
                  << budget << " us" << std::endl;
        const std::string where = wayName(way) + "_" + std::to_string(frames);
        RecordProperty("worst_us_" + where, (int)worst);
        RecordProperty("mean_us_" + where, (int)mean);
        EXPECT_LT(mean, budget) << "two decks keep up on average";
    }
}

// The second risk of the S3 map: a deck analyses every set it loads (the sections always; the tempo
// when the set brings no grid). With A3TUNES_TEST_SET_A (a copy of a real set): the process's CPU
// time from the load until the sections are in, first with an empty cache (decoding and analysis),
// then again with them cached (decoding only); the difference is the analysis.
TEST_F(DeckEngineTest, AnalysisCostWhenAsked)
{
    const auto path = juce::SystemStats::getEnvironmentVariable("A3TUNES_TEST_SET_A", {});
    if (path.isEmpty())
        GTEST_SKIP() << "A3TUNES_TEST_SET_A is not set";
    const auto cpuSeconds = [] {
        rusage usage{};
        getrusage(RUSAGE_SELF, &usage);
        return (double)usage.ru_utime.tv_sec + (double)usage.ru_stime.tv_sec
               + ((double)usage.ru_utime.tv_usec + (double)usage.ru_stime.tv_usec) / 1e6;
    };
    const auto cacheFile = temp.dir.getChildFile("cost/analysis.xml");
    double cpu[2]{}, wall[2]{};
    for (int round = 0; round < 2; ++round)
    {
        DeckEngine engine(cacheFile);
        engine.prepareToPlay(block, rate);
        const auto set = setOf(juce::File(path));
        const auto cpuBefore = cpuSeconds();
        const auto wallBefore = juce::Time::getMillisecondCounterHiRes();
        ASSERT_EQ(engine.load(0, set), juce::String());
        ASSERT_TRUE(uitest::pumpUntil([&] { return engine.deck(0).player().isReady() && !engine.deck(0).sectionBars().empty(); },
                                      300000));
        cpu[round] = cpuSeconds() - cpuBefore;
        wall[round] = (juce::Time::getMillisecondCounterHiRes() - wallBefore) / 1000.0;
    }
    std::printf("[ analysis ] load with analysis: %.1f s CPU, %.1f s wall; cached: %.1f s CPU, %.1f s wall; the analysis "
                "costs %.1f s CPU\n",
                cpu[0], wall[0], cpu[1], wall[1], cpu[0] - cpu[1]);
    RecordProperty("analysis_cpu_s", juce::String(cpu[0] - cpu[1], 1).toStdString());
}

// ---- the tempo row (plan tunes-tempo-sync-master): what a tempo other than 0 % does ----------------------

// An original (one file, no stems) plays through the same player: under key lock at +25 % it is heard and
// runs at its tempo (the stretchers' latency off what is heard).
TEST_F(DeckEngineTest, AnOriginalUnderKeyLockPlaysAtItsTempo)
{
    auto engine = engineWith(true, false, false, false, true, StripMode::original);
    auto& player = engine->deck(0).player();
    player.setKeyLock(true);
    player.setSpeed(1.25);
    player.setPosition(1.0);
    player.play();
    const auto heard = render(*engine, 4 * halfSecond);
    EXPECT_TRUE(player.isKeyLocked());
    EXPECT_GT(energy(tail(heard[0])), 1e-4) << "the Original is heard";
    const auto played = 4 * halfSecond * block / rate;
    EXPECT_NEAR(player.getPosition() - 1.0, 1.25 * played, 0.15) << "track seconds at 1.25 per second";
}

// 3D REC at a tempo other than 0 %: a press now lands on the beat the deck plays (its grid at its playhead),
// not on the beat the wall clock would give at 0 %.
TEST_F(DeckEngineTest, ARecordedPressAtAnotherTempoLandsOnTheBeatPlayed)
{
    auto engine = engineWith(true, false, false, false);
    auto& host = engine->deck(0);
    auto& player = host.player();
    player.setKeyLock(true);
    player.setSpeed(1.25);
    player.setPosition(1.0);
    player.play();
    host.setRecording(true);
    ASSERT_TRUE(host.isRecording()) << "the tiny set has a grid";
    render(*engine, 4 * halfSecond); // 2 s: the track at 3.5 s (beat 6), not 3.0 s (beat 5)
    const auto beatPlayed = host.playheadBeat();
    EXPECT_NEAR(beatPlayed, 6.0, 0.5);
    ASSERT_EQ(host.recordPress(0, motionlite::Shape::orbit, true, 7), TrackEvents::Record::added);
    ASSERT_TRUE(host.lastRecorded().has_value());
    EXPECT_NEAR(host.lastRecorded()->beat, beatPlayed, 0.51) << "now, on the beat played (QUANTIZE may round it)";
}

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

    // Every channel the engine renders (zonelayout: MAIN, BOOTH, the phones at their places).
    static Channels renderAll(DeckEngine& engine, int blocks)
    {
        Channels out((size_t)zonelayout::channels);
        juce::AudioBuffer<float> buffer(zonelayout::channels, block);
        for (int b = 0; b < blocks; ++b)
        {
            engine.getNextAudioBlock(juce::AudioSourceChannelInfo(buffer));
            for (int c = 0; c < zonelayout::channels; ++c)
                out[(size_t)c].insert(out[(size_t)c].end(), buffer.getReadPointer(c), buffer.getReadPointer(c) + block);
        }
        return out;
    }

    // The zone's first `ports` channels of a render.
    static Channels zoneOf(const Channels& all, OutputZone zone, int ports)
    {
        const auto first = all.begin() + zonelayout::first(zone);
        return Channels(first, first + ports);
    }

    // The phones' pair.
    static Channels render(DeckEngine& engine, int blocks)
    {
        return zoneOf(renderAll(engine, blocks), OutputZone::phones, 2);
    }

    static Channels renderZone(DeckEngine& engine, int blocks, OutputZone zone, int ports)
    {
        return zoneOf(renderAll(engine, blocks), zone, ports);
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

    static std::shared_ptr<SpeakerDecoder> mainDecoder(const juce::String& fixture, int order = 3)
    {
        juce::String error;
        std::shared_ptr<SpeakerDecoder> decoder =
            SpeakerDecoder::load(speakerfix::layoutFixture(fixture), error, ZoneTuning{std::nullopt, true, 0.0f, order});
        EXPECT_NE(decoder, nullptr) << error;
        return decoder;
    }

    static std::shared_ptr<SpeakerDecoder> boothDecoder(const juce::String& fixture, int order = 3)
    {
        juce::String error;
        std::shared_ptr<SpeakerDecoder> decoder =
            SpeakerDecoder::loadBooth(speakerfix::layoutFixture(fixture), error, ZoneTuning{std::nullopt, true, 0.0f, order});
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
    juce::AudioBuffer<float> buffer(zonelayout::channels, block);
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

// MAIN decodes its layout from both decks, at its place; the phones' binaural decoder runs beside it (all
// three outputs play at once).
TEST_F(DeckEngineTest, MainGetsItsLayoutFromBothDecks)
{
    auto onlyA = engineWith(true, true, true, false);
    auto onlyB = engineWith(true, false, true, true);
    auto both = engineWith(true, true, true, true);
    for (auto* engine : {onlyA.get(), onlyB.get(), both.get()})
    {
        engine->setZone(OutputZone::main, mainDecoder("default-4.1"));
        EXPECT_EQ(engine->zoneOutputs(OutputZone::main), 5);
        EXPECT_EQ(engine->zoneOutputs(OutputZone::booth), 0);
        EXPECT_TRUE(engine->deck(0).spatialPorts().settings().phonesDecoderOn.load()) << "the phones play too";
    }
    const auto a = renderZone(*onlyA, halfSecond, OutputZone::main, zonelayout::zoneWidth),
               b = renderZone(*onlyB, halfSecond, OutputZone::main, zonelayout::zoneWidth),
               ab = renderZone(*both, halfSecond, OutputZone::main, zonelayout::zoneWidth);
    for (int c = 0; c < 5; ++c)
    {
        EXPECT_GT(energy(ab[(size_t)c]), 1e-6) << "output " << c + 1;
        EXPECT_LT(largestDifference(ab[(size_t)c], sum(a[(size_t)c], b[(size_t)c])), 1e-4f) << "output " << c + 1;
    }
    for (int c = 5; c < zonelayout::zoneWidth; ++c)
        EXPECT_EQ(energy(ab[(size_t)c]), 0.0) << "channel " << c + 1;

    both->setZone(OutputZone::main, nullptr);
    EXPECT_EQ(both->zoneOutputs(OutputZone::main), 0);
    EXPECT_EQ(energy(renderZone(*both, 4, OutputZone::main, 1)[0]), 0.0) << "a zone without a decoder is silent";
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
    auto onlyB = engineWith(true, false, true, true);
    auto both = engineWith(true, true, true, true);
    both->mixer().channel(0).volume.store(0.0f);
    for (auto* engine : {onlyB.get(), both.get()})
        engine->setZone(OutputZone::main, mainDecoder("default-4.1"));
    const auto b = renderAll(*onlyB, halfSecond), heard = renderAll(*both, halfSecond);
    for (const auto& [zone, ports] : {std::pair{OutputZone::phones, 2}, {OutputZone::main, 5}})
        for (int c = 0; c < ports; ++c)
        {
            const auto at = (size_t)(zonelayout::first(zone) + c);
            EXPECT_GT(energy(heard[at]), 1e-6) << "channel " << at + 1;
            EXPECT_LT(largestDifference(tail(heard[at]), tail(b[at])), 1e-5f) << "channel " << at + 1;
        }
}

// Without a layout MAIN and BOOTH are silent and their meters fall; the phones play.
TEST_F(DeckEngineTest, WithoutDecodersOnlyThePhonesPlay)
{
    auto engine = engineWith(true, true, true, true);
    const auto heard = renderAll(*engine, halfSecond);
    for (int c = 0; c < 2 * zonelayout::zoneWidth; ++c)
        EXPECT_EQ(energy(heard[(size_t)c]), 0.0) << "channel " << c + 1;
    for (int side = 0; side < 2; ++side)
        EXPECT_GT(energy(heard[(size_t)(zonelayout::first(OutputZone::phones) + side)]), 1e-4);
    EXPECT_EQ(engine->mixer().takeOutputLevel(Mixer::Output::main).peak, 0.0f);
    EXPECT_EQ(engine->mixer().takeOutputLevel(Mixer::Output::booth).peak, 0.0f);
    EXPECT_GT(engine->mixer().takeOutputLevel(Mixer::Output::phones).peak, 0.0f);
}

// A caller with a stereo buffer (fewer channels than the zones' layout: a test, a plain device) hears the
// phones' pair on its two channels, as the engine played before the zones; MAIN and BOOTH are not written
// over it, and the phones are the same samples as at their place in the full layout.
TEST_F(DeckEngineTest, AStereoBufferGetsThePhonesPair)
{
    auto full = engineWith(true, true, true, true);
    auto stereo = engineWith(true, true, true, true);
    for (auto* engine : {full.get(), stereo.get()})
        engine->setZone(OutputZone::main, mainDecoder("default-4.1"));
    const auto expected = render(*full, halfSecond);
    Channels heard(2);
    juce::AudioBuffer<float> buffer(2, block);
    for (int b = 0; b < halfSecond; ++b)
    {
        stereo->getNextAudioBlock(juce::AudioSourceChannelInfo(buffer));
        for (int side = 0; side < 2; ++side)
            heard[(size_t)side].insert(heard[(size_t)side].end(), buffer.getReadPointer(side),
                                       buffer.getReadPointer(side) + block);
    }
    for (int side = 0; side < 2; ++side)
    {
        EXPECT_GT(energy(heard[(size_t)side]), 1e-4) << "side " << side;
        EXPECT_EQ(heard[(size_t)side], expected[(size_t)side]) << "side " << side;
    }
}

// BOOTH decodes its own layout (a3-core's booth zone) from the same mix before MAIN, at its own place: at
// the levels' tops it is exactly what that layout as MAIN would be; MAIN is the same with or without it,
// and the phones are the same with or without either zone.
TEST_F(DeckEngineTest, TheBoothDecodesItsOwnLayoutAtItsOwnPlace)
{
    auto mainOnly = engineWith(true, true, true, true);
    auto withBooth = engineWith(true, true, true, true);
    auto boothAsMain = engineWith(true, true, true, true);
    auto phonesOnly = engineWith(true, true, true, true);
    mainOnly->setZone(OutputZone::main, mainDecoder("default-4.1"));
    withBooth->setZone(OutputZone::main, mainDecoder("default-4.1"));
    withBooth->setZone(OutputZone::booth, boothDecoder("booth-6.1"));
    boothAsMain->setZone(OutputZone::main, boothDecoder("booth-6.1"));
    EXPECT_EQ(withBooth->zoneOutputs(OutputZone::booth), 7);

    const auto main = renderAll(*mainOnly, halfSecond), both = renderAll(*withBooth, halfSecond),
               reference = renderAll(*boothAsMain, halfSecond), phones = renderAll(*phonesOnly, halfSecond);
    for (int c = 0; c < 5; ++c)
        EXPECT_EQ(both[(size_t)c], main[(size_t)c]) << "MAIN, output " << c + 1 << ", as without the Booth";
    const auto boothAt = (size_t)zonelayout::first(OutputZone::booth);
    for (size_t p = 0; p < 7; ++p)
    {
        EXPECT_GT(energy(both[boothAt + p]), 1e-6) << "BOOTH output " << p + 1;
        EXPECT_EQ(both[boothAt + p], reference[p]) << "BOOTH output " << p + 1 << ": the booth layout's decode";
    }
    const auto phonesAt = (size_t)zonelayout::first(OutputZone::phones);
    for (size_t side = 0; side < 2; ++side)
        EXPECT_EQ(both[phonesAt + side], phones[phonesAt + side]) << "the phones as without the zones";
}

// Each zone at an order of its own on one bus: MAIN 3 beside BOOTH 2 plays what MAIN plays when everything is 3 and
// what BOOTH plays when everything is 2, sample for sample; so does everything at 1, and the phones by their own.
TEST_F(DeckEngineTest, EachOutputPlaysAtItsOwnOrder)
{
    const auto play = [this](int main, int booth, int phones) {
        auto engine = engineWith(true, true, true, true);
        engine->setZone(OutputZone::main, mainDecoder("default-4.1", main));
        engine->setZone(OutputZone::booth, boothDecoder("booth-6.1", booth));
        engine->setOrders(std::max({main, booth, phones}), phones);
        return renderAll(*engine, halfSecond);
    };
    const auto boothAt = (size_t)zonelayout::first(OutputZone::booth), phonesAt = (size_t)zonelayout::first(OutputZone::phones);
    const auto three = play(3, 3, 3), two = play(2, 2, 2), one = play(1, 1, 1), mixed = play(3, 2, 1);
    for (size_t p = 0; p < 5; ++p)
    {
        EXPECT_GT(energy(mixed[p]), 1e-6);
        EXPECT_EQ(mixed[p], three[p]) << "MAIN at 3 beside a BOOTH at 2, output " << p + 1;
        if (p > 0) // the sub plays W, the same at every order
            EXPECT_GT(largestDifference(two[p], three[p]), 1e-4f) << "another order is another decode, output " << p + 1;
    }
    for (size_t p = 0; p < 7; ++p)
    {
        EXPECT_GT(energy(mixed[boothAt + p]), 1e-6);
        EXPECT_EQ(mixed[boothAt + p], two[boothAt + p]) << "BOOTH at 2 on a bus of 3, output " << p + 1;
    }
    for (size_t side = 0; side < 2; ++side)
    {
        EXPECT_GT(energy(one[phonesAt + side]), 1e-4);
        EXPECT_EQ(mixed[phonesAt + side], one[phonesAt + side]) << "the phones at 1 on a bus of 3";
        EXPECT_GT(largestDifference(one[phonesAt + side], three[phonesAt + side]), 1e-3f);
    }
}

// The orders changed while both decks play allocate nothing on the audio thread afterwards.
TEST_F(DeckEngineTest, NoAllocationAfterTheOrdersChange)
{
    auto engine = engineWith(true, true, true, true);
    engine->setZone(OutputZone::main, mainDecoder("default-4.1"));
    juce::AudioBuffer<float> buffer(zonelayout::channels, block);
    for (int b = 0; b < 16; ++b)
        engine->getNextAudioBlock(juce::AudioSourceChannelInfo(buffer));
    for (const auto& [bus, phones] : {std::pair{3, 1}, {2, 2}, {1, 1}, {3, 3}})
    {
        engine->setZone(OutputZone::main, mainDecoder("default-4.1", bus));
        engine->setOrders(bus, phones);
        int allocated = 0, freed = 0;
        {
            alloccount::Scope counting;
            for (int b = 0; b < 64; ++b)
                engine->getNextAudioBlock(juce::AudioSourceChannelInfo(buffer));
            allocated = alloccount::allocations.load();
            freed = alloccount::deallocations.load();
        }
        EXPECT_EQ(allocated, 0) << "bus " << bus << ", phones " << phones;
        EXPECT_EQ(freed, 0) << "bus " << bus << ", phones " << phones;
    }
}

// What a lower order saves, printed: both decks playing on all three outputs, everything at one order.
TEST_F(DeckEngineTest, BlockTimeByOrder)
{
    for (int order : {3, 2, 1})
    {
        auto engine = engineWith(true, true, true, true);
        engine->setZone(OutputZone::main, mainDecoder("default-4.1", order));
        engine->setZone(OutputZone::booth, boothDecoder("default-4.1", order));
        engine->setOrders(order, order);
        juce::AudioBuffer<float> buffer(zonelayout::channels, block);
        for (int b = 0; b < 64; ++b)
            engine->getNextAudioBlock(juce::AudioSourceChannelInfo(buffer));
        const int blocks = 2 * (int)rate / block;
        const auto start = std::chrono::steady_clock::now();
        for (int b = 0; b < blocks; ++b)
            engine->getNextAudioBlock(juce::AudioSourceChannelInfo(buffer));
        const auto mean = std::chrono::duration<double, std::micro>(std::chrono::steady_clock::now() - start).count() / blocks;
        std::cout << "[ timing   ] order " << order << ": mean " << mean << " us a block of " << block << std::endl;
        EXPECT_LT(mean, 1e6 * block / rate) << "two decks keep up on average";
    }
}

// MAIN never reaches BOOTH (it takes the mix before MAIN, as in Core); BOOTH never reaches MAIN or the
// phones; each is exact silence at 0. The phones sit after MAIN.
TEST_F(DeckEngineTest, MainAndBoothLevelsAreIndependent)
{
    auto unity = engineWith(true, true, true, true);
    auto mainDown = engineWith(true, true, true, true);
    auto boothDown = engineWith(true, true, true, true);
    for (auto* engine : {unity.get(), mainDown.get(), boothDown.get()})
    {
        engine->setZone(OutputZone::main, mainDecoder("default-4.1"));
        engine->setZone(OutputZone::booth, boothDecoder("default-4.1"));
    }
    mainDown->mixer().main.store(0.0f);
    boothDown->mixer().booth.store(0.0f);
    const auto u = renderAll(*unity, halfSecond), m = renderAll(*mainDown, halfSecond), b = renderAll(*boothDown, halfSecond);
    const auto boothAt = (size_t)zonelayout::first(OutputZone::booth), phonesAt = (size_t)zonelayout::first(OutputZone::phones);
    for (size_t c = 0; c < 5; ++c)
    {
        EXPECT_EQ(energy(tail(m[c])), 0.0) << "MAIN 0 is silence, output " << c + 1;
        EXPECT_EQ(b[c], u[c]) << "BOOTH leaves MAIN alone, output " << c + 1;
        EXPECT_GT(energy(u[boothAt + c]), 1e-6);
        EXPECT_EQ(m[boothAt + c], u[boothAt + c]) << "MAIN leaves BOOTH alone, output " << c + 1;
        EXPECT_EQ(energy(tail(b[boothAt + c])), 0.0) << "BOOTH 0 is silence, output " << c + 1;
    }
    for (size_t side = 0; side < 2; ++side)
    {
        EXPECT_EQ(b[phonesAt + side], u[phonesAt + side]) << "BOOTH leaves the phones alone";
        EXPECT_EQ(energy(tail(m[phonesAt + side])), 0.0) << "the phones sit after MAIN";
    }
}

// Each zone's header meter reads its decoder's outputs after its level; PHONES the phones' pair.
TEST_F(DeckEngineTest, TheZoneMetersReadTheirDecodersOutputs)
{
    for (const auto zone : {OutputZone::main, OutputZone::booth})
    {
        const auto meter = zone == OutputZone::main ? Mixer::Output::main : Mixer::Output::booth;
        auto engine = engineWith(true, true, true, true);
        engine->setZone(zone, zone == OutputZone::main ? mainDecoder("default-4.1") : boothDecoder("default-4.1"));
        engine->mixer().phones.store(0.0f);
        const auto heard = renderZone(*engine, halfSecond, zone, 5);
        float loudest = 0.0f;
        for (const auto& port : heard)
            for (const auto x : std::vector<float>(port.end() - 4 * block, port.end()))
                loudest = std::max(loudest, std::abs(x));
        engine->mixer().takeOutputLevel(meter);
        engine->mixer().takeOutputLevel(Mixer::Output::phones); // past PHONES' glide down
        renderAll(*engine, 4);
        const auto level = engine->mixer().takeOutputLevel(meter);
        EXPECT_GT(level.peak, 0.3f * loudest);
        EXPECT_GT(level.rms, 1e-3f);
        EXPECT_LT(engine->mixer().takeOutputLevel(Mixer::Output::phones).peak, 1e-6f) << "PHONES 0: the phones' meter falls";
    }
}

// A zone standing at 0 rests: its decoder does not run, its channels are silent; raised again it decodes
// again, gliding up from silence. The other zone and the phones play on.
TEST_F(DeckEngineTest, AZoneAtZeroRests)
{
    for (const auto zone : {OutputZone::main, OutputZone::booth})
    {
        auto engine = engineWith(true, true, true, true);
        engine->setZone(OutputZone::main, mainDecoder("default-4.1"));
        engine->setZone(OutputZone::booth, boothDecoder("default-4.1"));
        auto& level = zone == OutputZone::main ? engine->mixer().main : engine->mixer().booth;
        const auto other = zone == OutputZone::main ? OutputZone::booth : OutputZone::main;
        renderAll(*engine, 4);
        EXPECT_EQ(engine->zoneDecodes(zone), 4);
        level.store(0.0f);
        renderAll(*engine, 8); // its 10 ms glide down
        const auto before = engine->zoneDecodes(zone);
        const auto resting = renderAll(*engine, 16);
        EXPECT_EQ(engine->zoneDecodes(zone), before) << "nothing decoded while it stands at 0";
        for (int c = 0; c < 5; ++c)
        {
            EXPECT_EQ(energy(resting[(size_t)(zonelayout::first(zone) + c)]), 0.0) << "output " << c + 1;
            EXPECT_GT(energy(resting[(size_t)(zonelayout::first(other) + c)]), 1e-6) << "the other zone plays on";
        }
        level.store(1.0f);
        const auto back = renderAll(*engine, 8);
        EXPECT_EQ(engine->zoneDecodes(zone), before + 8);
        EXPECT_GT(energy(back[(size_t)zonelayout::first(zone)]), 1e-6);
    }
}

// The headphone curve acts on the phones alone.
TEST_F(DeckEngineTest, ThePhonesCurveActsOnThePhonesOnly)
{
    auto flat = engineWith(true, true, true, true);
    auto curved = engineWith(true, true, true, true);
    for (auto* engine : {flat.get(), curved.get()})
        engine->setZone(OutputZone::main, mainDecoder("default-4.1"));
    ASSERT_TRUE(curved->setPhonesEq("Sennheiser-HD650"));
    EXPECT_EQ(curved->phonesCurve(), "Sennheiser-HD650");
    EXPECT_FALSE(curved->setPhonesEq("Koss-PortaPro"));
    ASSERT_TRUE(curved->setPhonesEq("Sennheiser-HD650"));
    uitest::pumpUntil([] { return false; }, 300); // the convolution loads its curve on its own thread
    const auto f = renderAll(*flat, halfSecond), c = renderAll(*curved, halfSecond);
    const auto phonesAt = (size_t)zonelayout::first(OutputZone::phones);
    for (size_t side = 0; side < 2; ++side)
        EXPECT_GT(largestDifference(tail(c[phonesAt + side]), tail(f[phonesAt + side])), 1e-3f) << "the curve is heard";
    for (size_t p = 0; p < 5; ++p)
        EXPECT_EQ(c[p], f[p]) << "MAIN untouched, output " << p + 1;
}

TEST_F(DeckEngineTest, NoAllocationWithAllThreeOutputs)
{
    auto engine = engineWith(true, true, true, true);
    engine->setZone(OutputZone::main, mainDecoder("default-4.1"));
    engine->setZone(OutputZone::booth, boothDecoder("booth-6.1"));
    ASSERT_TRUE(engine->setPhonesEq("AKG-K702"));
    juce::AudioBuffer<float> buffer(zonelayout::channels, block);
    for (int b = 0; b < 16; ++b)
        engine->getNextAudioBlock(juce::AudioSourceChannelInfo(buffer));
    uitest::pumpUntil([] { return false; }, 300); // the curve is in before the count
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
    EXPECT_EQ(allocated, 0);
    EXPECT_EQ(freed, 0);
}

// Review Focus 1: both decks playing with key lock, a loop and live shots. Records the worst and the mean
// block against the block's real time; fails only above it. All three outputs play at once now: the phones
// alone (no layout), MAIN and BOOTH on Core's default 4.1 beside them, and that with a headphone curve.
TEST_F(DeckEngineTest, BlockTimeWithTwoDecks)
{
    enum class Way { phonesOnly, allThree, allThreeCurve };
    const auto wayName = [](Way way) {
        switch (way)
        {
        case Way::phonesOnly: return std::string("phones_only");
        case Way::allThree: return std::string("main_booth_phones");
        case Way::allThreeCurve: return std::string("main_booth_phones_curve");
        }
        return std::string();
    };
    for (const int frames : {64, 128, 256})
        for (const auto way : {Way::phonesOnly, Way::allThree, Way::allThreeCurve})
    {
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
        if (way != Way::phonesOnly)
        {
            engine->setZone(OutputZone::main, mainDecoder("default-4.1"));
            engine->setZone(OutputZone::booth, boothDecoder("default-4.1"));
        }
        if (way == Way::allThreeCurve)
            ASSERT_TRUE(engine->setPhonesEq("Beyerdynamic-DT770PRO-250Ohms"));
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
        juce::AudioBuffer<float> buffer(zonelayout::channels, frames);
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
        if (way != Way::phonesOnly)
            EXPECT_EQ(engine->zoneDecodes(OutputZone::booth), blocks) << "the Booth's decoder ran every block";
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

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

// Review Focus 1: both decks playing with key lock, a loop and live shots, at 64 and 128 frames.
// Records the worst and the mean block against the block's real time; fails only above it.
TEST_F(DeckEngineTest, BlockTimeWithTwoDecks)
{
    for (const int frames : {64, 128})
    {
        auto engine = std::make_unique<DeckEngine>();
        engine->prepareToPlay(frames, rate);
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
        juce::AudioBuffer<float> buffer(2, frames);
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
        const auto budget = 1e6 * frames / rate;
        const auto mean = total / (blocks - 64);
        std::cout << "[ timing   ] " << frames << " frames: worst " << worst << " us, mean " << mean << " us, budget "
                  << budget << " us" << std::endl;
        RecordProperty("worst_us_" + std::to_string(frames), (int)worst);
        RecordProperty("mean_us_" + std::to_string(frames), (int)mean);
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

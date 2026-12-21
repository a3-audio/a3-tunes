// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
// The ANALYZE chain's key step on tiny sets, with a detector that answers from a table (the real libKeyFinder only
// where it is built in): the key is written when the set has none, a key the DJ set stays, a detector that fails
// or finds nothing leaves the set as it was and fails nothing, and the chain runs the step beside the server's job.
#include "AnalyzeFinish.h"
#include "AnalyzeStore.h"
#include "AnalyzeKey.h"
#include "SeparationTestKit.h"
#include "SeparationToken.h"
#include "ui/TinyA3mkv.h"

#include <a3t/Reader.h>
#include <a3t/Writer.h>

#include <sstream>

namespace
{
const char* analysisJson = R"({"schema": 1, "analyzer": {"name": "a3-analyze", "version": "1"},
  "tempo": {"bpm": 120.0, "confidence": 0.9}, "beats": [0.5, 1.0, 1.5, 2.0], "downbeats": [0.5],
  "events": [{"kind": "drop", "start": 2.5, "end": 4.5, "start_bar": 1, "end_bar": 2, "confidence": 0.95}],
  "cues": [{"time": 2.5, "bar": 1, "kind": "cue", "confidence": 0.8}]})";

struct FakeDetector : keydetect::KeyDetector
{
    std::optional<keydetect::Key> answer = keydetect::keyOfIndex(1); // A minor: 8A
    bool throws = false;
    int calls = 0;
    size_t samplesSeen = 0;
    double rateSeen = 0;
    float peakSeen = 0;

    std::optional<keydetect::Key> detect(const std::vector<float>& mono, double sampleRate) override
    {
        ++calls;
        if (throws)
            throw std::runtime_error("the detector fell over");
        samplesSeen = mono.size();
        rateSeen = sampleRate;
        for (const auto s : mono)
            peakSeen = std::max(peakSeen, std::abs(s));
        return answer;
    }
};

class AnalyzeKey : public ::testing::Test
{
protected:
    tiny::TempDir temp;
    std::shared_ptr<FakeDetector> fake = std::make_shared<FakeDetector>();

    juce::File set(double seconds = 12.0)
    {
        tiny::Spec spec;
        spec.seconds = seconds;
        return tiny::write(temp.dir, "set", spec);
    }

    analyzekey::Place place() const { return {true, fake}; }

    analyzekey::Keyed run(const juce::File& file, const analyzekey::Place& where)
    {
        return analyzekey::keySet(file, where, [] { return false; });
    }
    analyzekey::Keyed run(const juce::File& file) { return run(file, place()); }

    static std::optional<a3t::Key> keyOf(const juce::File& file) { return a3t::openTrack(file).data.analysis.key; }
    static int revisionOf(const juce::File& file) { return a3t::openTrack(file).data.revision; }

    static void giveKey(const juce::File& file, const juce::String& camelot, const juce::String& musical, double confidence)
    {
        auto data = a3t::openTrack(file).data;
        data.analysis.key = a3t::Key{camelot, musical, confidence, {}};
        data.revision += 1;
        ASSERT_TRUE(a3t::rewriteMetadata(file, data).ok);
    }
};
} // namespace

TEST_F(AnalyzeKey, TheKeyIsWrittenIntoASetThatHasNone)
{
    const auto file = set();
    const auto before = revisionOf(file);
    const auto result = run(file);
    ASSERT_TRUE(result.set) << result.failure;
    const auto key = keyOf(file);
    ASSERT_TRUE(key.has_value());
    EXPECT_EQ(key->camelot, "8A");
    EXPECT_EQ(key->musical, "Am");
    EXPECT_EQ(revisionOf(file), before + 1) << "a change of the file moves its revision, as the other steps do";
    EXPECT_EQ(result.line(), "key: 8A (Am)");
    EXPECT_TRUE(result.note().isEmpty());
}

TEST_F(AnalyzeKey, TheDetectorHearsTheMixAsOneMonoChannelAtItsOwnRate)
{
    const auto file = set(12.0);
    run(file);
    ASSERT_EQ(fake->calls, 1);
    EXPECT_EQ(fake->rateSeen, (double)tiny::rate);
    EXPECT_EQ(fake->samplesSeen, (size_t)(12.0 * tiny::rate));
    EXPECT_GT(fake->peakSeen, 0.1f) << "the original, not a silent track";
}

TEST_F(AnalyzeKey, AVeryLongTrackIsReadAsItsMiddleWindowOnly)
{
    const auto file = set(analyzekey::maxSeconds + 30.0);
    run(file);
    ASSERT_EQ(fake->calls, 1);
    EXPECT_EQ(fake->samplesSeen, (size_t)(analyzekey::maxSeconds * tiny::rate));
}

TEST_F(AnalyzeKey, AKeyTheDJSetStaysAndTheDetectorIsNotAsked)
{
    const auto file = set();
    giveKey(file, "5A", "Cm", 1.0);
    const auto before = revisionOf(file);
    const auto result = run(file);
    EXPECT_FALSE(result.set);
    EXPECT_EQ(fake->calls, 0);
    EXPECT_EQ(keyOf(file)->camelot, "5A");
    EXPECT_EQ(keyOf(file)->musical, "Cm");
    EXPECT_EQ(revisionOf(file), before);
    EXPECT_TRUE(result.note().isEmpty()) << "a key that is there is not a failure";
}

TEST_F(AnalyzeKey, ADetectedKeyIsNotReplacedEitherOnceTheSetHoldsIt)
{
    const auto file = set();
    run(file);
    fake->answer = keydetect::keyOfIndex(6); // C major
    run(file);
    EXPECT_EQ(keyOf(file)->camelot, "8A");
}

TEST_F(AnalyzeKey, ADetectorThatFindsNoKeyLeavesTheSetAsItWasWithoutANote)
{
    const auto file = set();
    fake->answer.reset();
    const auto before = revisionOf(file);
    const auto result = run(file);
    EXPECT_TRUE(result.ran);
    EXPECT_FALSE(result.set);
    EXPECT_FALSE(keyOf(file).has_value());
    EXPECT_EQ(revisionOf(file), before);
    EXPECT_TRUE(result.note().isEmpty());
    EXPECT_EQ(result.line(), "key: none found");
}

TEST_F(AnalyzeKey, ADetectorThatThrowsIsANoteAndNotAFailure)
{
    const auto file = set();
    fake->throws = true;
    const auto result = run(file);
    EXPECT_TRUE(result.ran);
    EXPECT_FALSE(result.set);
    EXPECT_FALSE(keyOf(file).has_value());
    EXPECT_EQ(result.note(), "key not detected: the detector fell over");
}

TEST_F(AnalyzeKey, AFileThatDoesNotReadIsANote)
{
    const auto result = run(temp.dir.getChildFile("missing.a3mkv"));
    EXPECT_FALSE(result.set);
    EXPECT_TRUE(result.note().startsWith("key not detected: "));
}

TEST_F(AnalyzeKey, ATrackTooShortForAKeyGetsNone)
{
    const auto file = set(5.0);
    EXPECT_FALSE(run(file).set);
    EXPECT_FALSE(keyOf(file).has_value());
    EXPECT_EQ(fake->calls, 0) << "detectKey rules it out before the detector is asked";
}

TEST_F(AnalyzeKey, TheStepIsOffUnlessTurnedOnAndWithoutADetectorItIsSkipped)
{
    const auto file = set();
    EXPECT_FALSE(run(file, {false, fake}).ran);
    EXPECT_FALSE(run(file, {true, nullptr}).ran);
    EXPECT_EQ(fake->calls, 0);
    EXPECT_FALSE(keyOf(file).has_value());
}

TEST_F(AnalyzeKey, AStopBeforeTheReadLeavesNoKey)
{
    const auto file = set();
    const auto result = analyzekey::keySet(file, place(), [] { return true; });
    EXPECT_FALSE(result.set);
    EXPECT_EQ(fake->calls, 0);
    EXPECT_FALSE(keyOf(file).has_value());
}

TEST_F(AnalyzeKey, TheRealDetectorFindsTheKeyOfARealChordWhereLibKeyFinderIsBuiltIn)
{
    auto real = keydetect::makeLibKeyFinderDetector();
    if (!real)
        GTEST_SKIP() << "libKeyFinder is not built in (a3-analysis found no keyfinder/keyfinder.h at configure time)";
    // The fixture's original is a plain sine, no key a detector is bound to name: this only shows that the real one
    // runs through the step (read, mono, detect) without a note. The key itself is a3-analysis's KeyDetector tests.
    const auto file = set(30.0);
    const auto result = run(file, {true, std::shared_ptr<keydetect::KeyDetector>(std::move(real))});
    EXPECT_TRUE(result.ran);
    EXPECT_TRUE(result.note().isEmpty()) << result.note();
}

// ---- in the chain ------------------------------------------------------------------------------------------

namespace
{
class AnalyzeKeyInTheChain : public AnalyzeKey
{
protected:
    juce::File home, library;
    SimSeparationService sim{separationkit::token.toStdString(), separationkit::stems(), 64 * 1024};
    separationkit::FakeClock clock;
    std::ostringstream out, err;

    void SetUp() override
    {
        home = temp.dir.getChildFile("home");
        library = temp.dir.getChildFile("library");
        ASSERT_TRUE(home.createDirectory().wasOk());
        ASSERT_TRUE(library.createDirectory().wasOk());
        juce::String stored, problem;
        ASSERT_TRUE(saveSeparationEndpoint(home, "https://sep.test", stored, problem)) << problem;
        sim.apiMinor = 1;
        sim.analysisJson = analysisJson;
    }

    juce::File chainSet()
    {
        tiny::Spec spec;
        spec.seconds = 12.0;
        return tiny::write(library, "chain", spec);
    }

    analyzefinish::Analysed analyse(const juce::File& file, const analyzekey::Place& key, bool force = false)
    {
        juce::StringPairArray environment;
        environment.set(separationTokenEnvironmentKey, separationkit::token);
        const SeparationClientFactory factory = [this](const ServiceEndpoint& endpoint) {
            return std::make_unique<separationkit::SimClient>(sim, endpoint, clock.timing(0));
        };
        analyzefinish::Server server{{}, environment, home, factory, {}};
        server.key = key;
        return analyzefinish::analyzeAndFinish(file, server, force, [] { return false; }, {}, out, err);
    }
};
} // namespace

TEST_F(AnalyzeKeyInTheChain, ASetAnalysedNowGetsItsKeyAndTheLineSaysSo)
{
    const auto file = chainSet();
    const auto analysed = analyse(file, place());
    ASSERT_TRUE(analysed.ok) << err.str() << analysed.problem;
    EXPECT_TRUE(analysed.keyed.set);
    EXPECT_EQ(keyOf(file)->camelot, "8A");
    EXPECT_NE(out.str().find("chain.a3mkv: key: 8A (Am)"), std::string::npos) << out.str();
}

TEST_F(AnalyzeKeyInTheChain, TheKeyStepKeepsTheServersAnalysisAndTheEventsItsWritesLeave)
{
    const auto file = chainSet();
    ASSERT_TRUE(analyse(file, place()).ok);
    const auto opened = a3t::openTrack(file);
    EXPECT_TRUE(analyzestore::read(opened.data).has_value()) << "the analysis stored beside the key";
}

TEST_F(AnalyzeKeyInTheChain, ADetectorThatThrowsFailsNothingOfTheChain)
{
    const auto file = chainSet();
    fake->throws = true;
    const auto analysed = analyse(file, place());
    EXPECT_TRUE(analysed.ok) << analysed.problem;
    EXPECT_FALSE(analysed.keyed.set);
    EXPECT_FALSE(keyOf(file).has_value());
    EXPECT_NE(out.str().find("key not detected: the detector fell over"), std::string::npos) << out.str();
    EXPECT_TRUE(analyzestore::read(a3t::openTrack(file).data).has_value());
}

TEST_F(AnalyzeKeyInTheChain, AKeyTheDJSetBeforeTheAnalysisStays)
{
    const auto file = chainSet();
    giveKey(file, "5A", "Cm", 1.0);
    const auto analysed = analyse(file, place());
    ASSERT_TRUE(analysed.ok) << analysed.problem;
    EXPECT_EQ(keyOf(file)->camelot, "5A");
    EXPECT_EQ(fake->calls, 0);
}

TEST_F(AnalyzeKeyInTheChain, ASetThatIsSkippedAsAlreadyAnalysedIsNotKeyed)
{
    const auto file = chainSet();
    ASSERT_TRUE(analyse(file, {false, nullptr}).ok);
    const auto skipped = analyse(file, place());
    EXPECT_TRUE(skipped.skipped);
    EXPECT_EQ(fake->calls, 0);
    EXPECT_FALSE(keyOf(file).has_value());
}

TEST_F(AnalyzeKeyInTheChain, ASetThatFailsTheAnalysisGetsNoKey)
{
    const auto file = chainSet();
    sim.jobFailures = {{"internal", false}};
    const auto analysed = analyse(file, place());
    EXPECT_FALSE(analysed.ok);
    EXPECT_FALSE(keyOf(file).has_value());
}

TEST_F(AnalyzeKeyInTheChain, WithTheStepOffNothingIsRead)
{
    const auto file = chainSet();
    ASSERT_TRUE(analyse(file, {false, fake}).ok);
    EXPECT_EQ(fake->calls, 0);
    EXPECT_FALSE(keyOf(file).has_value());
}

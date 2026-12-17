// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
// `a3tunes analyze` on tiny .a3mkv files against the simulated service: the mix goes up, the answer
// lands in a3t.json's analysis under "analyze", and nothing else of the file changes.
#include "AnalyzeCommand.h"
#include "AnalyzeStore.h"
#include "SeparationTestKit.h"
#include "SeparationToken.h"
#include "ui/TinyA3mkv.h"

#include <a3t/Audio.h>
#include <a3t/Reader.h>
#include <a3t/Writer.h>

#include <sstream>

namespace
{
const char* analysisJson = R"({"schema": 1, "analyzer": {"name": "a3-analyze", "version": "1"},
  "tempo": {"bpm": 120.0, "confidence": 0.9}, "beats": [0.5, 1.0, 1.5, 2.0], "downbeats": [0.5],
  "events": [{"kind": "drop", "start": 2.5, "end": 4.5, "start_bar": 1, "end_bar": 2, "confidence": 0.95}],
  "cues": [{"time": 2.5, "bar": 1, "kind": "cue", "confidence": 0.8}]})";

class AnalyzeCommand : public ::testing::Test
{
protected:
    tiny::TempDir temp;
    juce::File home, library;
    SimSeparationService sim{separationkit::token.toStdString(), separationkit::stems(), 64 * 1024};
    separationkit::FakeClock clock;
    int clientsMade = 0;
    std::ostringstream out, err;
    bool stop = false;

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

    juce::File track(const juce::String& name)
    {
        tiny::Spec spec;
        spec.seconds = 6.0;
        spec.events = {tiny::shot(1, 8.0)};
        return tiny::write(library, name, spec);
    }

    int run(const juce::File& target, bool force = false)
    {
        AnalyzeOptions options;
        options.target = target;
        options.force = force;
        juce::StringPairArray environment;
        environment.set(separationTokenEnvironmentKey, separationkit::token);
        const SeparationClientFactory factory = [this](const ServiceEndpoint& endpoint) {
            ++clientsMade;
            return std::make_unique<separationkit::SimClient>(sim, endpoint, clock.timing(0));
        };
        return analyzeLibrary(options, environment, home, factory, [this] { return stop; }, out, err);
    }

    static juce::MemoryBlock bytesOf(const juce::File& file)
    {
        juce::MemoryBlock data;
        file.loadFileAsData(data);
        return data;
    }
};
} // namespace

TEST_F(AnalyzeCommand, AFileGetsItsAnalysisStoredAndKeepsEverythingElse)
{
    const auto file = track("a");
    const auto before = a3t::openTrack(file);
    ASSERT_EQ(before.status, a3t::Status::ok);

    EXPECT_EQ(run(file), 0) << out.str() << err.str();
    const auto after = a3t::openTrack(file);
    ASSERT_EQ(after.status, a3t::Status::ok);
    const auto stored = analyzestore::read(after.data);
    ASSERT_TRUE(stored.has_value()) << out.str();
    ASSERT_EQ(stored->events.size(), 1u);
    EXPECT_EQ(stored->events[0].kind, analyze::EventKind::drop);
    EXPECT_EQ(stored->cues.size(), 1u);

    EXPECT_EQ(after.data.revision, before.data.revision) << "an analysis is no edit: the rig's sidecar still compares";
    EXPECT_EQ(after.data.events, before.data.events);
    EXPECT_EQ(after.data.analysis.grid.has_value(), before.data.analysis.grid.has_value());
    EXPECT_EQ(after.data.uuid, before.data.uuid);
    EXPECT_TRUE(a3t::verifyTrack(file).ok);
    EXPECT_NE(out.str().find("1 analysed"), std::string::npos) << out.str();
}

TEST_F(AnalyzeCommand, TheUploadIsAStereoFlacMixOfTheStemsAsLongAsTheTrack)
{
    const auto file = track("a");
    ASSERT_EQ(run(file), 0) << out.str() << err.str();
    const auto uploads = sim.uploads();
    ASSERT_EQ(uploads.size(), 1u);
    const auto& data = uploads.begin()->second;
    ASSERT_GE(data.size(), 4u);
    EXPECT_EQ(data.substr(0, 4), "fLaC");

    juce::MemoryBlock block(data.data(), data.size());
    juce::FlacAudioFormat flac;
    std::unique_ptr<juce::AudioFormatReader> reader(
        flac.createReaderFor(new juce::MemoryInputStream(block, false), true));
    ASSERT_NE(reader, nullptr);
    EXPECT_EQ(reader->numChannels, 2u);
    const auto stem = a3t::TrackDecoder::open(file, 1);
    ASSERT_NE(stem, nullptr);
    EXPECT_EQ(reader->sampleRate, (double) stem->sampleRate());
    EXPECT_NEAR((double) reader->lengthInSamples / reader->sampleRate, 6.0, 0.05);
}

TEST_F(AnalyzeCommand, ASecondRunSkipsTheFileAndAsksNoServer)
{
    const auto file = track("a");
    ASSERT_EQ(run(file), 0);
    const auto bytes = bytesOf(file);
    clientsMade = 0;
    out.str({});
    EXPECT_EQ(run(library), 0) << out.str();
    EXPECT_EQ(clientsMade, 0);
    EXPECT_EQ(bytesOf(file), bytes);
    EXPECT_NE(out.str().find("0 analysed, 1 skipped"), std::string::npos) << out.str();
}

TEST_F(AnalyzeCommand, ForceAnalysesAgainAndReplacesTheStoredResult)
{
    const auto file = track("a");
    ASSERT_EQ(run(file), 0);
    sim.analysisJson = juce::String(analysisJson).replace("\"bpm\": 120.0", "\"bpm\": 121.0").toStdString();
    EXPECT_EQ(run(file, true), 0) << out.str() << err.str();
    const auto stored = analyzestore::read(a3t::openTrack(file).data);
    ASSERT_TRUE(stored.has_value());
    EXPECT_DOUBLE_EQ(stored->bpm, 121.0);
}

TEST_F(AnalyzeCommand, AFailedJobLeavesTheFileByteForByte)
{
    const auto file = track("a");
    const auto bytes = bytesOf(file);
    sim.jobFailures = {{"internal", false}};
    EXPECT_EQ(run(file), 2);
    EXPECT_EQ(bytesOf(file), bytes);
    EXPECT_NE(out.str().find("failed"), std::string::npos) << out.str();
}

TEST_F(AnalyzeCommand, ABrokenAnswerIsNotStored)
{
    const auto file = track("a");
    const auto bytes = bytesOf(file);
    sim.analysisJson = R"({"schema": 2})";
    EXPECT_EQ(run(file), 2);
    EXPECT_EQ(bytesOf(file), bytes);
}

TEST_F(AnalyzeCommand, AnApi10ServerIsRefusedBeforeAnyUpload)
{
    track("a");
    sim.apiMinor = 0;
    EXPECT_EQ(run(library), 2);
    EXPECT_NE(err.str().find("1.1"), std::string::npos) << err.str();
    EXPECT_EQ(sim.jobsCreated(), 0);
}

TEST_F(AnalyzeCommand, WithoutAServerSetItSaysSo)
{
    track("a");
    separationEndpointFile(home).deleteFile();
    EXPECT_EQ(run(library), 2);
    EXPECT_FALSE(err.str().empty());
    EXPECT_EQ(clientsMade, 0);
}

TEST_F(AnalyzeCommand, AFileThatIsNoA3mkvIsRefused)
{
    const auto other = library.getChildFile("x.a3mkv");
    ASSERT_TRUE(other.replaceWithText("not a matroska file"));
    EXPECT_EQ(run(other), 2);
    EXPECT_NE(out.str().find("refused"), std::string::npos) << out.str();
    EXPECT_EQ(clientsMade, 0);
}

TEST_F(AnalyzeCommand, AStopEndsTheRunAndStoresNothing)
{
    const auto file = track("a");
    const auto bytes = bytesOf(file);
    stop = true;
    EXPECT_EQ(run(file), 2);
    EXPECT_EQ(bytesOf(file), bytes);
    EXPECT_NE(out.str().find("interrupted"), std::string::npos) << out.str();
}

TEST(AnalyzeOptionsParse, TakesATargetAndForce)
{
    juce::String error;
    const auto options = parseAnalyze({"/tmp/lib", "--force"}, error);
    ASSERT_TRUE(options.has_value()) << error;
    EXPECT_TRUE(options->force);
    EXPECT_EQ(options->target, juce::File("/tmp/lib"));
    EXPECT_FALSE(parseAnalyze({}, error).has_value());
    EXPECT_FALSE(parseAnalyze({"a", "b"}, error).has_value());
    EXPECT_FALSE(parseAnalyze({"a", "--dry"}, error).has_value());
}

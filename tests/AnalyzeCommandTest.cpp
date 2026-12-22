// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
// `a3tunes analyze` on tiny .a3mkv files against the simulated service: the four stems go up as one
// 8-channel FLAC (an original-only file as its stereo original), the answer
// lands in a3t.json's analysis under "analyze", and nothing else of the file changes.
#include "AnalyzeCommand.h"
#include "AnalyzeResult.h"
#include "AnalyzeStore.h"
#include "SeparationTestKit.h"
#include "SeparationToken.h"
#include "ui/TinyA3mkv.h"

#include <a3t/Audio.h>
#include <a3t/Reader.h>
#include <a3t/Sidecar.h>
#include <a3t/Writer.h>

#include <algorithm>
#include <cmath>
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

    std::unique_ptr<juce::AudioFormatReader> uploadedFlac() const
    {
        const auto uploads = sim.uploads();
        if (uploads.size() != 1)
            return nullptr;
        const auto& data = uploads.begin()->second;
        if (data.size() < 4 || data.substr(0, 4) != "fLaC")
            return nullptr;
        auto* stream = new juce::MemoryInputStream(data.data(), data.size(), true);
        juce::FlacAudioFormat flac;
        return std::unique_ptr<juce::AudioFormatReader>(flac.createReaderFor(stream, true));
    }

    std::vector<juce::var> createBodies() const
    {
        std::vector<juce::var> bodies;
        for (const auto& request : sim.requests())
            if (request.method == "POST" && request.path == "/v1/jobs")
                bodies.push_back(juce::JSON::parse(juce::String(request.body)));
        return bodies;
    }

    juce::StringArray sentStemNames() const
    {
        juce::StringArray names;
        const auto bodies = createBodies();
        if (bodies.size() == 1 && bodies[0]["stems"].isArray())
            for (const auto& name : *bodies[0]["stems"].getArray())
                names.add(name.toString());
        return names;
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

TEST_F(AnalyzeCommand, TheUploadIsTheFourStemsAsAnEightChannelFlacOnePairEach)
{
    const auto file = track("a");
    ASSERT_EQ(run(file), 0) << out.str() << err.str();
    const auto reader = uploadedFlac();
    ASSERT_NE(reader, nullptr);
    ASSERT_EQ(reader->numChannels, 8u);
    const auto first = a3t::TrackDecoder::open(file, 1);
    ASSERT_NE(first, nullptr);
    EXPECT_EQ(reader->sampleRate, (double) first->sampleRate());
    EXPECT_NEAR((double) reader->lengthInSamples / reader->sampleRate, 6.0, 0.05);

    constexpr int frames = 4096;
    juce::AudioBuffer<float> uploaded(8, frames);
    ASSERT_TRUE(reader->read(&uploaded, 0, frames, 0, true, true));
    for (int stem = 1; stem <= 4; ++stem)
    {
        const auto decoder = a3t::TrackDecoder::open(file, stem);
        ASSERT_NE(decoder, nullptr);
        juce::AudioBuffer<float> expected(decoder->channels(), frames);
        ASSERT_EQ(decoder->read(expected.getArrayOfWritePointers(), frames), frames);
        for (int channel = 0; channel < 2; ++channel)
        {
            const auto source = std::min(channel, decoder->channels() - 1);
            float worst = 0;
            for (int i = 0; i < frames; ++i)
                worst = std::max(worst, std::abs(uploaded.getSample(2 * (stem - 1) + channel, i) - expected.getSample(source, i)));
            EXPECT_LT(worst, 1.0e-3f) << "pair " << stem << " channel " << channel << " is not stem " << stem;
        }
    }
}

TEST_F(AnalyzeCommand, TheJobNamesTheStemsByTheirLabelsInBusOrder)
{
    const auto file = track("a");
    ASSERT_EQ(run(file), 0) << out.str() << err.str();
    EXPECT_EQ(sentStemNames(), (juce::StringArray{"drums", "bass", "other", "vocals"}));
}

TEST_F(AnalyzeCommand, LabelsThatNameNoRoleTakeTheNamesOfTheFilesModelSet)
{
    tiny::Spec spec;
    spec.seconds = 3.0;
    spec.stemLabels = {"Kick+Bass", "Hats", "Synths", "Voice"};
    a3t::StemSource source;
    source.method = a3t::separatorMethod;
    source.modelSet = "space4";
    spec.stemSource = source;
    const auto file = tiny::write(library, "b", spec);
    ASSERT_EQ(run(file), 0) << out.str() << err.str();
    EXPECT_EQ(sentStemNames(), (juce::StringArray{"low", "tops", "music", "vocals"}));
}

TEST_F(AnalyzeCommand, AnOriginalOnlyFileUploadsTheOriginalAsAStereoMixWithoutStemNames)
{
    tiny::Spec spec;
    spec.seconds = 3.0;
    spec.stems = 0;
    const auto file = tiny::write(library, "original", spec);
    ASSERT_EQ(run(file), 0) << out.str() << err.str();
    const auto reader = uploadedFlac();
    ASSERT_NE(reader, nullptr);
    EXPECT_EQ(reader->numChannels, 2u);
    EXPECT_NEAR((double) reader->lengthInSamples / reader->sampleRate, 3.0, 0.05);
    const auto posts = createBodies();
    ASSERT_EQ(posts.size(), 1u);
    EXPECT_TRUE(posts[0]["stems"].isVoid() || posts[0]["stems"].isUndefined());

    constexpr int frames = 4096;
    juce::AudioBuffer<float> uploaded(2, frames);
    ASSERT_TRUE(reader->read(&uploaded, 0, frames, 0, true, true));
    const auto original = a3t::TrackDecoder::open(file, 0);
    ASSERT_NE(original, nullptr);
    juce::AudioBuffer<float> expected(original->channels(), frames);
    ASSERT_EQ(original->read(expected.getArrayOfWritePointers(), frames), frames);
    for (int i = 0; i < frames; i += 97)
        EXPECT_NEAR(uploaded.getSample(0, i), expected.getSample(0, i), 1.0e-3f);
}

TEST_F(AnalyzeCommand, ASetBuiltWithoutAnOriginalGoesUpAsItsFourStemsLikeAnyOtherAndNothingSaysFault)
{
    tiny::Spec spec;
    spec.seconds = 3.0;
    spec.noOriginal = true;
    const auto file = tiny::write(library, "stems-only", spec);
    ASSERT_EQ(run(file), 0) << out.str() << err.str();
    EXPECT_EQ(sim.jobsCreated(), 1);
    const auto reader = uploadedFlac();
    ASSERT_NE(reader, nullptr);
    EXPECT_EQ(reader->numChannels, 8u);
    EXPECT_EQ(sentStemNames(), (juce::StringArray{"drums", "bass", "other", "vocals"}));
    EXPECT_TRUE(analyzestore::read(a3t::openTrack(file).data).has_value());
    const juce::String said(out.str() + err.str());
    for (const auto* word : {"silent", "no original", "warning", "error", "\nrefused", "\nfailed"})
        EXPECT_FALSE(("\n" + said).containsIgnoreCase(word)) << said;
    EXPECT_NE(said.indexOf("ok  "), -1) << said;
}

TEST(AnalyzeStemNames, LabelsThatNameTheRolesAreUsedAsTheServerSpellsThem)
{
    EXPECT_EQ(analyzeStemNames({" Low", "TOPS", "Music ", "vocals"}, {}),
              (juce::StringArray{"low", "tops", "music", "vocals"}));
    EXPECT_EQ(analyzeStemNames({"Bass", "Drums", "Vocals", "Other"}, {}),
              (juce::StringArray{"bass", "drums", "vocals", "other"}));
}

TEST(AnalyzeStemNames, OtherwiseTheModelSetsNamesThenTheStemCreatorsBusOrder)
{
    const juce::StringArray space4{"low", "tops", "music", "vocals"};
    EXPECT_EQ(analyzeStemNames({"A", "B", "C", "D"}, space4), space4);
    EXPECT_EQ(analyzeStemNames({"low", "bass", "music", "vocals"}, space4), space4) << "two bass roles are no answer";
    EXPECT_EQ(analyzeStemNames({"A", "B", "C", "D"}, {}), (juce::StringArray{"drums", "bass", "other", "vocals"}));
    EXPECT_EQ(analyzeStemNames({"A", "B", "C", "D"}, {"piano", "x", "y", "z"}),
              (juce::StringArray{"drums", "bass", "other", "vocals"}));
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

// Every set the command visits gets the 3D-events check, whatever else it skips: an analysed set with its stems and
// no event (neither in the file nor in its sidecar) gets them by rules v5, without a server; a set with events is not
// touched; a set without stems or grid says so on its line.
namespace
{
const char* dropAtBarTenJson = R"({"schema": 1, "analyzer": {"name": "a3-analyze", "version": "1"},
  "tempo": {"bpm": 240.0, "confidence": 0.9}, "beats": [0.5, 0.75, 1.0, 1.25], "downbeats": [0.5, 1.5, 2.5],
  "events": [{"kind": "drop", "start": 10.5, "end": 14.5, "start_bar": 10, "end_bar": 14, "confidence": 0.95}]})";

juce::File analysedSet(const juce::File& library, const juce::String& name, tiny::Spec spec)
{
    spec.seconds = 20.0;
    spec.bpm = 240.0;
    spec.firstBeat = 0.5;
    const auto file = tiny::write(library, name, spec);
    const auto parsed = analyze::parse(juce::String(dropAtBarTenJson));
    EXPECT_TRUE(std::holds_alternative<analyze::Result>(parsed));
    EXPECT_EQ(analyzestore::store(file, std::get<analyze::Result>(parsed)), juce::String());
    return file;
}

bool saysOn(const std::string& out, const juce::String& name, const juce::String& words)
{
    juce::StringArray lines;
    lines.addLines(juce::String(out));
    for (const auto& line : lines)
        if (line.contains(name) && line.contains(words))
            return true;
    return false;
}
} // namespace

TEST_F(AnalyzeCommand, AnAnalysedSetWithStemsAndNoEventsGetsThemWithoutAServer)
{
    const auto file = analysedSet(library, "bare", {});
    ASSERT_TRUE(a3t::openTrackWithSidecar(file).data.events.empty());
    EXPECT_EQ(run(library), 0) << out.str() << err.str();
    EXPECT_EQ(clientsMade, 0) << "nothing to analyse: the server is not asked";
    EXPECT_FALSE(a3t::openTrackWithSidecar(file).data.events.empty()) << out.str();
    EXPECT_TRUE(saysOn(out.str(), "bare.a3mkv", "events added")) << out.str();
    EXPECT_NE(out.str().find("3D events: 1 added"), std::string::npos) << out.str();
}

TEST_F(AnalyzeCommand, ASetWithEventsIsNotTouchedAndSaysEventsPresent)
{
    tiny::Spec spec;
    spec.events = {tiny::shot(1, 8.0)};
    const auto file = analysedSet(library, "done", spec);
    const auto bytes = bytesOf(file);
    EXPECT_EQ(run(library), 0) << out.str() << err.str();
    EXPECT_EQ(bytesOf(file), bytes);
    EXPECT_FALSE(a3t::sidecarFileFor(file).exists()) << "no sidecar is written for it";
    EXPECT_TRUE(saysOn(out.str(), "done.a3mkv", "skipped, events present")) << out.str();
}

TEST_F(AnalyzeCommand, ASetWithoutStemsOrGridSaysSoOnItsLine)
{
    tiny::Spec original;
    original.stems = 0;
    analysedSet(library, "original", original);
    tiny::Spec noGrid;
    noGrid.grid = false;
    analysedSet(library, "nogrid", noGrid);
    EXPECT_EQ(run(library), 0) << out.str() << err.str();
    EXPECT_TRUE(saysOn(out.str(), "original.a3mkv", "no stems")) << out.str();
    EXPECT_TRUE(saysOn(out.str(), "nogrid.a3mkv", "no grid")) << out.str();
}

// Four stems under only the prepare job's grid: the one upload stopped before its final analysis, which is asked now.
TEST_F(AnalyzeCommand, FourStemsUnderOnlyThePrepareJobsGridAreAnalysed)
{
    const auto file = tiny::write(library, "gridonly", tiny::Spec{});
    auto grid = std::get<analyze::Result>(analyze::parse(juce::String(analysisJson)));
    grid.complete = false;
    grid.events.clear();
    ASSERT_EQ(analyzestore::store(file, grid), juce::String());
    EXPECT_EQ(run(file), 0) << out.str() << err.str();
    EXPECT_EQ(sim.jobsCreated(), 1);
    const auto stored = analyzestore::read(a3t::openTrack(file).data);
    ASSERT_TRUE(stored.has_value());
    EXPECT_TRUE(stored->complete);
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
    EXPECT_NE(err.str().find("1.2"), std::string::npos) << err.str();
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

// A cue model that fails on the server is only visible in the answer's warnings: they are stored and said.
TEST_F(AnalyzeCommand, TheServersWarningsAreStoredAndPrintedUnderTheFilesLine)
{
    sim.analysisJson = R"({"schema": 1, "analyzer": {"name": "a3-analyze", "version": "1", "cues": "cue-detr"},
      "tempo": {"bpm": 120.0, "confidence": 0.9}, "beats": [0.5, 1.0], "downbeats": [0.5], "events": [], "cues": [],
      "warnings": ["the cue model failed: out of memory"]})";
    const auto file = track("a");
    EXPECT_EQ(run(file), 0) << out.str() << err.str();
    const auto stored = analyzestore::read(a3t::openTrack(file).data);
    ASSERT_TRUE(stored.has_value());
    EXPECT_EQ(stored->warnings, juce::StringArray{"the cue model failed: out of memory"});
    EXPECT_EQ(stored->analyzer.cues, "cue-detr");
    EXPECT_NE(out.str().find("\n  warning: the cue model failed: out of memory\n"), std::string::npos) << out.str();
}

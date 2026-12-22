// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "FakeToolRunner.h"
#include "InputTags.h"
#include "PathGuard.h"
#include "Prepare.h"
#include "AnalyzeStore.h"
#include "OneUpload.h"
#include "SeparationServer.h"
#include "SeparationTestKit.h"
#include "SeparationToken.h"
#include "TestAudio.h"
#include "a3t/Audio.h"
#include "a3t/Reader.h"
#include "a3t/Sidecar.h"
#include "a3t/Writer.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <future>
#include <mutex>
#include <cstdlib>
#include <map>
#include <regex>
#include <stdexcept>
#include <sys/stat.h>
#include <sstream>
#include <unistd.h>

namespace
{
const juce::String tokenId = "ak-IdShouldNeverAppear17";
const juce::String tokenSecret = "as-SecretShouldNeverAppear42";
const juce::String serverToken = "sep-ServerTokenShouldNeverAppear-93";
const juce::String serverUrl = "https://sep.example.org";
constexpr double trackSeconds = 20.0;

bool makeExecutable(const juce::File& file)
{
    return file.getParentDirectory().createDirectory().wasOk() && file.replaceWithText("#!/bin/sh\nexit 0\n")
        && file.setExecutePermission(true);
}

juce::String argAfter(const juce::StringArray& args, const juce::String& option)
{
    return args[args.indexOf(option) + 1];
}

// What the separation gives per stem: the groove, silence, or a groove of the wrong length.
enum class StemKind { groove, silence, tooShort };

void writeStem(const juce::File& file, int slot, StemKind kind)
{
    if (kind == StemKind::silence)
        testaudio::write(file, trackSeconds, {}, [](int, juce::int64) { return 0.0f; });
    else
        testaudio::writeGrooveStem(file, slot, kind == StemKind::tooShort ? trackSeconds - 1.0 : trackSeconds);
}

// The four stems as the server serves them, made once per kind.
const std::array<SimStem, 4>& servedStems(StemKind kind)
{
    static std::map<StemKind, std::array<SimStem, 4>> made;
    auto found = made.find(kind);
    if (found != made.end())
        return found->second;
    std::array<SimStem, 4> stems;
    const char* names[] = {"low", "tops", "music", "vocals"};
    juce::TemporaryFile temp(".flac");
    for (int s = 0; s < 4; ++s)
    {
        writeStem(temp.getFile(), s, kind);
        juce::MemoryBlock data;
        temp.getFile().loadFileAsData(data);
        stems[(size_t)s].name = names[s];
        stems[(size_t)s].content = std::string((const char*)data.getData(), data.getSize());
        stems[(size_t)s].sha256 = sha256Hex(stems[(size_t)s].content);
    }
    return made.emplace(kind, stems).first->second;
}

// The service client prepare is given, noting the work dir it was told to fill.
class RecordingClient : public separationkit::SimClient
{
public:
    RecordingClient(SimSeparationService& service, const ServiceEndpoint& endpoint, ClientTiming timing,
                    juce::File& workDirSeen)
        : SimClient(service, endpoint, std::move(timing)), workDir(workDirSeen)
    {
    }

    PrepareOutcome prepareTrack(const PrepareJob& job, const GridFn& onGrid, const ProgressFn& progress,
                                const StopFn& stop) override
    {
        workDir = job.workDir;
        return SimClient::prepareTrack(job, onGrid, progress, stop);
    }

private:
    juce::File& workDir;
};

// The server's analysis of the 20 s test groove at 120 bpm: a beat every 0.5 s, a downbeat every 2 s, a phrase
// cue at bar 4 and (final only) a drop from bar 4 to bar 8. `complete` false: the grid, without events.
std::string grooveAnalysis(bool complete)
{
    juce::StringArray beats, downbeats;
    for (int i = 0; i < 40; ++i)
        beats.add(juce::String(i * 0.5, 1));
    for (int i = 0; i < 10; ++i)
        downbeats.add(juce::String(i * 2.0, 1));
    const juce::String events = complete ? R"([{"kind": "drop", "start": 8.0, "end": 16.0, "start_bar": 4, "end_bar": 8,
                                                "confidence": 0.95, "evidence": {}}])"
                                         : "[]";
    return (R"({"schema": 1, "analyzer": {"name": "a3-analyze", "version": "1", "beats": "beat-this",
      "events": "a3-features-1", "cues": "cue-detr@caca89a"}, "tempo": {"bpm": 120.0, "confidence": 0.95},
      "beats": [)" + beats.joinIntoString(", ") + "], \"downbeats\": [" + downbeats.joinIntoString(", ")
            + R"(], "events": )" + events + R"(, "cues": [{"time": 8.0, "bar": 4, "kind": "cue", "confidence": 0.8}],
      "complete": )" + (complete ? "true" : "false") + R"(, "warnings": []})")
        .toStdString();
}

// The enrich step's web when no Discogs token is set: nothing may go out.
struct NoWeb : HttpTransport
{
    HttpResponse send(const HttpRequest& request) override
    {
        ADD_FAILURE() << "a lookup went out without a token: " << request.url;
        HttpResponse response;
        response.error = TransportError::connectFailed;
        return response;
    }
};

// Each stage once, in the order it was first entered.
juce::StringArray firstOfEach(const juce::StringArray& stages)
{
    juce::StringArray first;
    for (const auto& stage : stages)
        if (first.isEmpty() || first[first.size() - 1] != stage)
            first.add(stage);
    return first;
}

struct PrepareFixture : ::testing::Test
{
    juce::TemporaryFile temp;
    juce::File root, input, out, toolsDir;
    PrepareOptions options;
    PrepareEnvironment environment;
    FakeToolRunner runner;
    std::ostringstream progress, errors;

    StemKind stemKind = StemKind::groove;
    bool separatorFails = false;
    bool interruptDuringSeparation = false;
    bool interruptAfterSeparation = false;
    juce::File stemLibrary; // where the separation was told to write the stems
    juce::StringPairArray separatorEnvironment;

    // The separation server, made on the first request with the stems of `stemKind`.
    std::unique_ptr<SimSeparationService> sim;
    separationkit::FakeClock clock;
    std::vector<ServiceEndpoint> endpointsGiven;
    juce::StringArray stagesSeen;
    int apiMinor = 2;         // 1.2: the prepare job
    std::string gridJson = grooveAnalysis(false), analysisJson = grooveAnalysis(true);
    bool adderFails = false;  // stage 2's addStems refuses: the stems stay missing

    void SetUp() override
    {
        root = temp.getFile();
        ASSERT_TRUE(root.getChildFile("music").createDirectory().wasOk());
        input = root.getChildFile("music/My Track.wav");
        ASSERT_TRUE(testaudio::writeGrooveMix(input, trackSeconds, {44100.0, 2, 24, false}));
        out = root.getChildFile("out");
        toolsDir = root.getChildFile("tools");
        ASSERT_TRUE(toolsDir.createDirectory().wasOk());

        environment.home = root.getChildFile("home");
        ASSERT_TRUE(makeExecutable(environment.home.getChildFile(".local/share/a3-tunes/separator/bin/stemseparator")));
        environment.variables.set("MODAL_TOKEN_ID", tokenId);
        environment.variables.set("MODAL_TOKEN_SECRET", tokenSecret);
        environment.variables.set(separationTokenEnvironmentKey, serverToken);
        juce::String stored, problem;
        ASSERT_TRUE(saveSeparationEndpoint(environment.home, serverUrl, stored, problem)) << problem;
        environment.tempRoot = root.getChildFile("tmp");
        ASSERT_TRUE(environment.tempRoot.createDirectory().wasOk());
        clearInterrupt();

        options.input = input;
        options.out = out;
        // No Discogs token and no lookup over the network: the enrich step of stage 1 says so once.
        environment.seams.makeLookupTransport = [] { return std::make_unique<NoWeb>(); };
        // The key step off: a test that is not about it runs no detector (the key tests below turn on a fake one).
        environment.seams.key = analyzekey::Place{};
        environment.seams.addStems = [this](const juce::File& set, const a3t::AddStemsRequest& request) {
            if (!adderFails)
                return a3t::addStems(set, request);
            a3t::AddStemsResult refused;
            refused.error = "the stems do not fit (simulated)";
            return refused;
        };

        runner.handler = [this](const FakeToolRunner::Call& call) { return fakeTool(call); };
        environment.seams.makeClient = [this](const ServiceEndpoint& endpoint) -> std::unique_ptr<SeparationClient> {
            endpointsGiven.push_back(endpoint);
            return std::make_unique<RecordingClient>(service(), endpoint, clock.timing(0), stemLibrary);
        };
    }

    void TearDown() override
    {
        clearInterrupt();
        root.deleteRecursively();
    }

    SimSeparationService& service()
    {
        if (sim != nullptr)
            return *sim;
        sim = std::make_unique<SimSeparationService>(serverToken.toStdString(), servedStems(stemKind), 1 << 20);
        sim->apiMinor = apiMinor;
        sim->gridJson = gridJson;
        sim->analysisJson = analysisJson;
        sim->pollsQueued = 1;
        sim->pollsRunning = 2;
        if (separatorFails)
            sim->jobFailures = {{"grid:gpu_out_of_memory", false}}; // before the grid: nothing is written
        if (interruptDuringSeparation)
            sim->before = [](const SimRequest& request, int) -> std::optional<SimResponse> {
                if (request.method == "GET" && request.path.rfind("/v1/jobs/", 0) == 0
                    && request.path.find("/stems/") == std::string::npos)
                    requestInterrupt(); // as SIGINT would, while the server separates
                return std::nullopt;
            };
        if (interruptAfterSeparation)
            sim->after = [](const SimRequest& request, int, SimResponse&) {
                if (request.method == "DELETE")
                    requestInterrupt(); // Ctrl-C just after the stems came back
            };
        return *sim;
    }

    // Nothing was asked of any separator: no request to the server, no program run.
    bool nothingSent() const { return runner.calls.empty() && (sim == nullptr || sim->requests().empty()); }
    // No separation was started (a question to the server may have been asked).
    bool noJobStarted() const { return runner.calls.empty() && (sim == nullptr || sim->jobsCreated() == 0); }

    ToolResult fakeTool(const FakeToolRunner::Call& call)
    {
        const auto name = call.exe.getFileName();
        if (name == "stemseparator")
            return fakeSeparator(call);
        return {};
    }

    // Writes the set as the real separator does: <library>/<input's folder>/<title> - N - <name>.flac.
    ToolResult fakeSeparator(const FakeToolRunner::Call& call)
    {
        separatorEnvironment = call.environment;
        stemLibrary = juce::File(argAfter(call.args, "--library"));
        auto dir = stemLibrary.getChildFile("music");
        dir.createDirectory();
        const auto title = argAfter(call.args, "--title");
        const char* names[] = {"low", "tops", "music", "vocals"};
        for (int s = 0; s < 4; ++s)
            writeStem(dir.getChildFile(title + " - " + juce::String(s + 1) + " - " + names[s] + ".flac"), s, stemKind);
        ToolResult r;
        r.exitCode = 0;
        return r;
    }

    int run() { return prepare(options, environment, runner, progress, errors); }

    juce::File output() const { return out.getChildFile("My Track.a3mkv"); }

    juce::Array<juce::File> filesBelow(const juce::File& dir) const
    {
        return dir.findChildFiles(juce::File::findFiles | juce::File::findDirectories, true, "*",
                                  juce::File::FollowSymlinks::no);
    }

    // The names below `dir`, sorted; "<set>.lock" left out: a3t's addStems leaves its lock beside the set.
    juce::StringArray namesBelowWithoutLocks(const juce::File& dir) const
    {
        juce::StringArray names;
        for (const auto& f : filesBelow(dir))
            if (f.getFileExtension() != ".lock")
                names.add(f.getRelativePathFrom(dir));
        names.sort(false);
        return names;
    }

    juce::String listing(const juce::File& dir) const
    {
        juce::StringArray names;
        for (const auto& f : filesBelow(dir))
            names.add(f.getRelativePathFrom(dir));
        return names.joinIntoString(", ");
    }

    void expectNoToken() const
    {
        for (const auto& text : {progress.str(), errors.str()})
            for (const auto& value : {tokenId, tokenSecret, serverToken})
                EXPECT_EQ(text.find(value.toStdString()), std::string::npos) << text;
    }

    juce::File keptRoot() const { return environment.home.getChildFile(".local/share/a3-tunes/kept"); }

    juce::Array<juce::File> keptFolders() const
    {
        return keptRoot().findChildFiles(juce::File::findDirectories, false, "*", juce::File::FollowSymlinks::no);
    }

    // Stage 1's set is in --out and alone there, without stems.
    void expectSetWithoutStems() const
    {
        EXPECT_EQ(namesBelowWithoutLocks(out), juce::StringArray({output().getFileName()})) << listing(out);
        EXPECT_TRUE(oneupload::holdsOriginalOnly(output())) << "the set plays as its original";
        EXPECT_TRUE(a3t::verifyTrack(output()).ok) << a3t::verifyTrack(output()).error;
    }

    // A failure after the paid separation: the stems survive in one kept folder, owner-only, with a
    // note naming the stage, and the error names the folder. Nothing else is left but stage 1's set.
    void expectStemsKept(const juce::String& stage) const
    {
        expectSetWithoutStems();
        EXPECT_TRUE(filesBelow(environment.tempRoot).isEmpty()) << listing(environment.tempRoot);
        const auto kept = keptFolders();
        ASSERT_EQ(kept.size(), 1) << listing(keptRoot());
        const auto& folder = kept[0];
        EXPECT_TRUE(folder.getFileName().contains("My Track")) << folder.getFileName();
        struct stat info {};
        ASSERT_EQ(stat(folder.getFullPathName().toRawUTF8(), &info), 0);
        EXPECT_EQ(info.st_mode & 0777, 0700u);

        auto stems = folder.findChildFiles(juce::File::findFiles, false, "*.flac");
        stems.sort();
        ASSERT_EQ(stems.size(), 4) << listing(folder);
        EXPECT_EQ(stems[0].getFileName(), "My Track - 1 - low.flac");
        EXPECT_EQ(stems[3].getFileName(), "My Track - 4 - vocals.flac");
        const auto note = folder.getChildFile("kept.txt").loadFileAsString();
        EXPECT_TRUE(note.contains(input.getFullPathName())) << note;
        EXPECT_TRUE(note.contains("space4")) << note;
        EXPECT_TRUE(note.contains(stage)) << note;
        EXPECT_TRUE(errors.str().find(folder.getFullPathName().toStdString()) != std::string::npos) << errors.str();
        expectNoToken();
    }

    // A failed prepare leaves no file and no folder of its own in --out, and no work dir.
    void expectNothingLeft() const
    {
        EXPECT_TRUE(keptFolders().isEmpty()) << "nothing was paid for, nothing to keep: " << listing(keptRoot());
        EXPECT_TRUE(!out.exists() || filesBelow(out).isEmpty()) << listing(out);
        EXPECT_TRUE(filesBelow(environment.tempRoot).isEmpty()) << listing(environment.tempRoot);
    }
};

// prepare with the stemseparator program on the user's Modal account, as before the server
// (--separator-tool): the path 13.6i removes.
struct PrepareWithSeparatorTool : PrepareFixture
{
    void SetUp() override
    {
        PrepareFixture::SetUp();
        options.separatorTool = true;
        options.toolsDir = toolsDir;
        options.analyze = false; // the separation's own tests
    }
};

} // namespace

TEST_F(PrepareFixture, OneUploadWritesAVerifiedTrackWithStemsGridWaveformSectionsEventsAndHotCues)
{
    // A venv record lying around from `a3tunes setup` is not the server's version.
    ASSERT_TRUE(environment.home.getChildFile(".local/share/a3-tunes/separator/a3tunes-separator-version")
                    .replaceWithText("v03.3-2-gabc1234\n"));
    ASSERT_EQ(run(), 0) << errors.str();
    expectNoToken();

    EXPECT_TRUE(a3t::verifyTrack(output()).ok) << a3t::verifyTrack(output()).error;
    auto opened = a3t::openTrack(output());
    ASSERT_EQ(opened.status, a3t::Status::ok) << opened.error;
    EXPECT_EQ(opened.layout.audioTracks, 5);
    EXPECT_EQ(opened.layout.stemCount(), 4);

    const auto& data = opened.data;
    EXPECT_EQ(data.track.title, "My Track");
    auto track0 = a3t::probeAudio(output(), 0);
    ASSERT_TRUE(track0.has_value());
    EXPECT_EQ(track0->codecName, "flac");
    EXPECT_EQ(track0->sampleRate, 44100);
    EXPECT_EQ(track0->bitDepth, 24);
    EXPECT_EQ(data.stems[0].label, "low");
    EXPECT_EQ(data.stems[3].label, "vocals");

    ASSERT_TRUE(data.analysis.grid.has_value());
    EXPECT_NEAR(data.analysis.grid->bpm, 120.0, 1e-6) << "the server's beats, fitted";
    EXPECT_NEAR(data.analysis.grid->firstBeat, 0.0, 1e-6);
    EXPECT_EQ(data.analysis.grid->method, juce::String("unknown"));
    ASSERT_TRUE(data.analysis.bpm.has_value());
    EXPECT_NEAR(*data.analysis.bpm, 120.0, 1e-6);
    const auto stored = analyzestore::read(data);
    ASSERT_TRUE(stored.has_value());
    EXPECT_TRUE(stored->complete) << "the final analysis replaced the grid";
    EXPECT_EQ(stored->events.size(), 1u);

    ASSERT_TRUE(data.stemSource.has_value());
    EXPECT_EQ(data.stemSource->method, "a3-stem-separator");
    EXPECT_EQ(data.stemSource->modelSet, juce::String("space4"));
    EXPECT_EQ(data.stemSource->separatorVersion, juce::String("03.4 (v03.4-0-g0000000)")) << "the image's version from /v1/info";
    ASSERT_TRUE(data.stemSource->createdAt.has_value());
    EXPECT_TRUE(std::regex_match(data.stemSource->createdAt->toStdString(),
                                 std::regex(R"(\d{4}-\d\d-\d\dT\d\d:\d\d:\d\dZ)")));

    const auto played = a3t::openTrackWithSidecar(output()).data;
    EXPECT_EQ(data.events, played.events) << "rules v5 write into the file itself, no sidecar";
    EXPECT_EQ(data.cues.size(), played.cues.size()) << "so do the hot cues";
    EXPECT_GT(std::count_if(played.events.begin(), played.events.end(),
                            [](const a3t::Event& e) { return e.origin == a3t::Origin::prepared; }),
              0)
        << "rules v5 made the 3D events";
    EXPECT_GT(std::count_if(data.cues.begin(), data.cues.end(), [](const a3t::Cue& c) { return c.kind == a3t::Cue::Kind::hot; }),
              0)
        << "hot cues from the server's cues";

    auto waveform = a3t::readWaveform(output());
    ASSERT_TRUE(waveform.has_value());
    EXPECT_EQ(waveform->tracks, 5);
    EXPECT_EQ(waveform->columnsPerSecond, 150);
    EXPECT_TRUE(a3t::readSectionFeatures(output()).has_value());
    EXPECT_TRUE(a3t::readLevels(output()).has_value()) << "the levels rules v5 measured, in the file";

    // The set alone: its 3D events, hot cues and the stems' measured levels are all inside it.
    EXPECT_EQ(namesBelowWithoutLocks(out), juce::StringArray({"My Track.a3mkv"}))
        << listing(out);
    EXPECT_TRUE(stemLibrary.isAChildOf(environment.tempRoot)) << stemLibrary.getFullPathName();
    EXPECT_FALSE(stemLibrary.isAChildOf(out)) << "a library scan of --out would see the work dir";
    EXPECT_TRUE(filesBelow(environment.tempRoot).isEmpty()) << listing(environment.tempRoot);
    ASSERT_EQ(endpointsGiven.size(), 1u);
    EXPECT_EQ(endpointsGiven[0].baseUrl, serverUrl);
    EXPECT_EQ(endpointsGiven[0].token, serverToken) << "the token reaches the server only in its header";
    EXPECT_TRUE(runner.calls.empty()) << "no program runs for the separation";
    EXPECT_EQ(sim->deletedJobs().size(), 1u) << "the finished job is freed on the server";
    EXPECT_EQ(sim->jobsCreated(), 1) << "one job";
    EXPECT_EQ(sim->uploads().size(), 1u) << "one upload";
    EXPECT_EQ(sha256Hex(sim->uploads().begin()->second), sha256Hex(input)) << "the original as it is";
    EXPECT_TRUE(progress.str().find("min of audio") != std::string::npos) << progress.str();
    EXPECT_NE(progress.str().find("3D events: "), std::string::npos) << progress.str();
}

// Stage 1: the set is in --out with the original, the grid and the hot cues before any stem is fetched.
TEST_F(PrepareFixture, TheSetIsWrittenWithTheGridBeforeTheStemsArrive)
{
    bool checked = false;
    service().before = [&](const SimRequest& request, int) -> std::optional<SimResponse> {
        if (checked || request.path.find("/stems/") == std::string::npos)
            return std::nullopt;
        checked = true;
        const auto opened = a3t::openTrack(output());
        EXPECT_EQ(opened.status, a3t::Status::ok) << opened.error;
        EXPECT_EQ(opened.layout.audioTracks, 1) << "the original alone";
        EXPECT_TRUE(opened.data.analysis.grid.has_value());
        const auto stored = analyzestore::read(opened.data);
        EXPECT_TRUE(stored.has_value() && !stored->complete) << "the grid, its events still to come";
        EXPECT_FALSE(opened.data.cues.empty()) << "hot cues already";
        const auto waveform = a3t::readWaveform(output());
        EXPECT_TRUE(waveform.has_value() && waveform->tracks == 1);
        return std::nullopt;
    };
    std::vector<juce::File> placed;
    environment.seams.placeSet = [&placed](const juce::File& written, juce::String&) -> std::optional<juce::File> {
        placed.push_back(written);
        return written;
    };
    ASSERT_EQ(run(), 0) << errors.str();
    EXPECT_TRUE(checked);
    ASSERT_EQ(placed.size(), 1u);
    EXPECT_EQ(placed[0], output());
}

// What the DJ does between the stages stays: the grid moved, a hot cue set by hand, a tag.
TEST_F(PrepareFixture, ChangesMadeBetweenTheStagesSurviveTheStems)
{
    bool edited = false;
    service().before = [&](const SimRequest& request, int) -> std::optional<SimResponse> {
        if (edited || request.path.find("/stems/") == std::string::npos)
            return std::nullopt;
        edited = true; // the DJ, after stage 1 and before the first stem is in
        auto opened = a3t::openTrack(output());
        auto data = opened.data;
        data.analysis.grid->firstBeat = 0.25;
        data.analysis.grid->bpm = 119.5;
        data.analysis.grid->method = juce::String("manual");
        a3t::Cue mine;
        mine.kind = a3t::Cue::Kind::hot;
        mine.slot = 7;
        mine.time = 12.0;
        mine.name = "MINE";
        data.cues.push_back(mine);
        a3t::canonicalOrder(data);
        data.track.myTags.add("hand-tagged");
        data.revision = opened.data.revision + 1;
        EXPECT_TRUE(a3t::rewriteMetadata(output(), data).ok);
        return std::nullopt;
    };
    ASSERT_EQ(run(), 0) << errors.str();
    const auto after = a3t::openTrack(output());
    ASSERT_EQ(after.status, a3t::Status::ok);
    EXPECT_EQ(after.layout.audioTracks, 5);
    ASSERT_TRUE(after.data.analysis.grid.has_value());
    EXPECT_DOUBLE_EQ(after.data.analysis.grid->firstBeat, 0.25);
    EXPECT_DOUBLE_EQ(after.data.analysis.grid->bpm, 119.5);
    EXPECT_EQ(after.data.analysis.grid->method, juce::String("manual"));
    EXPECT_TRUE(std::any_of(after.data.cues.begin(), after.data.cues.end(),
                            [](const a3t::Cue& c) { return c.slot == 7 && c.name == "MINE"; }));
    EXPECT_TRUE(after.data.track.myTags.contains("hand-tagged"));
    EXPECT_TRUE(analyzestore::read(after.data)->complete);
}

TEST_F(PrepareFixture, AJobThatFailsAfterTheGridLeavesTheSetWithoutStemsAndExitsFour)
{
    service().jobFailures = {{"separation_failed", false}};
    PrepareFailure failure;
    environment.seams.onFailure = [&failure](const PrepareFailure& f) { failure = f; };
    EXPECT_EQ(run(), prepareStemsMissing) << errors.str();
    expectSetWithoutStems();
    EXPECT_TRUE(keptFolders().isEmpty()) << "no stem was paid for and fetched";
    EXPECT_NE(errors.str().find("stems missing: "), std::string::npos) << errors.str();
    EXPECT_NE(errors.str().find("separation_failed"), std::string::npos) << errors.str();
    EXPECT_NE(errors.str().find("again adds the stems"), std::string::npos) << errors.str();
    EXPECT_EQ(failure.serviceCode, "separation_failed");
    EXPECT_EQ(failure.setWithoutStems, output());
    expectNoToken();
}

TEST_F(PrepareFixture, RunningAgainOnASetWithoutStemsAddsThemAndKeepsTheSet)
{
    service().jobFailures = {{"separation_failed", false}};
    ASSERT_EQ(run(), prepareStemsMissing) << errors.str();
    const auto uuid = a3t::openTrack(output()).data.uuid;

    progress.str({});
    errors.str({});
    ASSERT_EQ(run(), 0) << errors.str();
    const auto after = a3t::openTrack(output());
    EXPECT_EQ(after.layout.audioTracks, 5);
    EXPECT_EQ(after.data.uuid, uuid) << "the same set, its stems added";
    EXPECT_NE(progress.str().find("holds the original only"), std::string::npos) << progress.str();
    EXPECT_EQ(sim->jobsCreated(), 2) << "the failed job kept no key: a new one";
}

TEST_F(PrepareFixture, AServerBelowApiOneTwoIsRefusedBeforeTheUpload)
{
    apiMinor = 1;
    EXPECT_EQ(run(), 2);
    EXPECT_TRUE(noJobStarted());
    EXPECT_NE(errors.str().find("1.2"), std::string::npos) << errors.str();
    expectNothingLeft();
}

TEST_F(PrepareFixture, TheCostAndLicenceLinesComeBeforeTheJobStarts)
{
    std::string printedWhenTheJobWasMade;
    service().before = [&](const SimRequest& request, int) -> std::optional<SimResponse> {
        if (request.method == "POST" && request.path == "/v1/jobs")
            printedWhenTheJobWasMade = progress.str();
        return std::nullopt;
    };
    ASSERT_EQ(run(), 0) << errors.str();
    EXPECT_NE(printedWhenTheJobWasMade.find("0.3 min of audio, set space4, about 18 GPU s (factor not measured), "
                                            "no price set, estimate"),
              std::string::npos)
        << printedWhenTheJobWasMade;
    EXPECT_NE(printedWhenTheJobWasMade.find("mdx23c_drumsep_6stem: cc-by-nc-sa-4.0"), std::string::npos)
        << printedWhenTheJobWasMade;
    EXPECT_NE(printedWhenTheJobWasMade.find("sep.example.org"), std::string::npos) << printedWhenTheJobWasMade;
}

TEST_F(PrepareFixture, TheSeparationReportsItsStagesInOrder)
{
    environment.seams.onStage = [this](const juce::String& stage) { stagesSeen.add(stage); };
    ASSERT_EQ(run(), 0) << errors.str();
    const juce::StringArray expected{"upload", "queued", "running", "grid",  "write",
                                     "enrich", "running", "download", "stems", "events"};
    EXPECT_EQ(firstOfEach(stagesSeen), expected) << stagesSeen.joinIntoString(",");
    for (const auto* line : {"  upload", "  queued", "  running", "  grid", "  download"})
        EXPECT_NE(progress.str().find(line), std::string::npos) << line << " in:\n" << progress.str();
}

TEST_F(PrepareFixture, EndpointOverridesTheStoredServer)
{
    options.endpoint = "other.example.org";
    ASSERT_EQ(run(), 0) << errors.str();
    ASSERT_EQ(endpointsGiven.size(), 1u);
    EXPECT_EQ(endpointsGiven[0].baseUrl, "https://other.example.org");
}

TEST_F(PrepareFixture, APlainHttpEndpointToAPublicHostIsRefusedBeforeAnything)
{
    options.endpoint = "http://203.0.113.7:8000";
    EXPECT_EQ(run(), 2);
    EXPECT_TRUE(endpointsGiven.empty());
    EXPECT_TRUE(nothingSent());
    EXPECT_TRUE(errors.str().find("https") != std::string::npos) << errors.str();
    expectNothingLeft();
}

TEST_F(PrepareFixture, NoServerSetStopsBeforeAnything)
{
    ASSERT_TRUE(separationEndpointFile(environment.home).deleteFile());
    EXPECT_EQ(run(), 2);
    EXPECT_TRUE(nothingSent());
    EXPECT_TRUE(errors.str().find("a3tunes server set") != std::string::npos) << errors.str();
    EXPECT_TRUE(errors.str().find("--endpoint") != std::string::npos) << errors.str();
    expectNothingLeft();
}

TEST_F(PrepareFixture, ARejectedTokenStopsBeforeTheUpload)
{
    environment.variables.set(separationTokenEnvironmentKey, "sep-NotTheServersToken-11");
    EXPECT_EQ(run(), 2);
    EXPECT_TRUE(noJobStarted());
    expectNothingLeft();
    expectNoToken();
    EXPECT_EQ(errors.str().find("sep-NotTheServersToken-11"), std::string::npos) << errors.str();
}

TEST_F(PrepareFixture, AModelSetTheServerLacksStopsBeforeTheUpload)
{
    options.models = "nosuchset";
    EXPECT_EQ(run(), 2);
    EXPECT_TRUE(noJobStarted());
    EXPECT_TRUE(errors.str().find("nosuchset") != std::string::npos) << errors.str();
    EXPECT_TRUE(errors.str().find("it offers specialist, ensemble4, space4") != std::string::npos)
        << "the sets the server does offer are named: " << errors.str();
    EXPECT_EQ(progress.str().find("min of audio"), std::string::npos) << "no cost line for a set nobody serves";
    expectNothingLeft();
}

TEST_F(PrepareFixture, AnIncompatibleServerStopsBeforeTheUpload)
{
    service().apiMajor = 2;
    EXPECT_EQ(run(), 2);
    EXPECT_TRUE(noJobStarted());
    EXPECT_FALSE(errors.str().empty());
    expectNothingLeft();
}

TEST_F(PrepareFixture, TheInputsTagsReachTheTrackBlock)
{
    const auto tagged = root.getChildFile("music/Aera - Turn It Up.flac");
    if (!testaudio::tagWithFfmpeg(input, tagged,
                                  {{"title", "Turn It Up"}, {"artist", "Aera"}, {"album", "Turn It Up EP"},
                                   {"track", "1/3"}, {"disc", "1/1"}, {"date", "2025-06-06"},
                                   {"album_artist", "Aera"}, {"REPLAYGAIN_TRACK_GAIN", "-7.64"},
                                   {"copyright", "Exit Strategy"}}))
        GTEST_SKIP() << "ffmpeg not available: cannot write a tagged FLAC";
    options.input = tagged;
    ASSERT_EQ(run(), 0) << errors.str();

    auto opened = a3t::openTrack(out.getChildFile("Aera - Turn It Up.a3mkv"));
    ASSERT_EQ(opened.status, a3t::Status::ok) << opened.error;
    const auto& track = opened.data.track;
    EXPECT_EQ(track.title, "Turn It Up") << "the tag wins over the file name";
    EXPECT_EQ(track.artist, "Aera");
    EXPECT_EQ(track.album, "Turn It Up EP");
    EXPECT_EQ(track.albumArtist, "Aera");
    EXPECT_EQ(track.year, 2025);
    EXPECT_EQ(track.trackNo, 1);
    EXPECT_EQ(track.discNo, 1);
    EXPECT_EQ(track.gainDb, 0.0);
    EXPECT_TRUE(track.comment.isEmpty() && track.sourceId.isEmpty());

    // Everything the file carries stays verbatim in track.tags, in file order.
    const auto expected = sourceTagsOf(readInputTags(tagged)).tags;
    ASSERT_GE(expected.size(), 9u);
    ASSERT_EQ(track.tags.size(), expected.size());
    for (size_t i = 0; i < expected.size(); ++i)
    {
        EXPECT_EQ(track.tags[i].name, expected[i].name) << i;
        EXPECT_EQ(track.tags[i].value, expected[i].value) << i;
    }
    const auto valueOfTag = [&](const juce::String& name) {
        for (const auto& tag : track.tags)
            if (tag.name == name)
                return tag.value;
        return juce::String("<missing>");
    };
    EXPECT_EQ(valueOfTag("copyright"), "Exit Strategy");
    EXPECT_EQ(valueOfTag("REPLAYGAIN_TRACK_GAIN"), "-7.64");
    EXPECT_EQ(valueOfTag("album_artist"), "Aera");
    EXPECT_TRUE(errors.str().find("skipped") == std::string::npos) << errors.str();
}

TEST_F(PrepareFixture, ATagTheFormatWouldRefuseIsSkippedAndCounted)
{
    const auto tagged = root.getChildFile("music/Bad Tag.flac");
    if (!testaudio::tagWithFfmpeg(input, tagged, {}) || !testaudio::runTool({"metaflac", "--remove-all-tags", tagged.getFullPathName()})
        || !testaudio::runTool({"metaflac", "--set-tag=COMMENT=bad Z value", "--set-tag=ARTIST=Aera", tagged.getFullPathName()}))
        GTEST_SKIP() << "ffmpeg or metaflac not available: cannot write a tagged FLAC";
    // metaflac refuses invalid UTF-8, so the Z is made one in the file itself.
    juce::MemoryBlock bytes;
    ASSERT_TRUE(tagged.loadFileAsData(bytes));
    const juce::String needle("bad Z value");
    const auto* data = static_cast<const char*>(bytes.getData());
    const auto* at = std::search(data, data + bytes.getSize(), needle.toRawUTF8(), needle.toRawUTF8() + needle.length());
    ASSERT_NE(at, data + bytes.getSize());
    bytes[(size_t)(at - data) + 4] = (char)0xFF;
    ASSERT_TRUE(tagged.replaceWithData(bytes.getData(), bytes.getSize()));

    options.input = tagged;
    EXPECT_EQ(run(), 0) << errors.str();
    EXPECT_NE(errors.str().find("1 tags skipped"), std::string::npos) << errors.str();
    auto opened = a3t::openTrack(out.getChildFile("Bad Tag.a3mkv"));
    ASSERT_EQ(opened.status, a3t::Status::ok) << opened.error;
    ASSERT_EQ(opened.data.track.tags.size(), 1u);
    EXPECT_EQ(opened.data.track.tags[0].name, "ARTIST");
    EXPECT_EQ(opened.data.track.artist, "Aera");
    EXPECT_TRUE(opened.data.track.comment.isEmpty());
}

TEST_F(PrepareFixture, AnInputWithoutTagsKeepsTheFileNameAsTitle)
{
    ASSERT_EQ(run(), 0) << errors.str();
    auto opened = a3t::openTrack(output());
    ASSERT_EQ(opened.status, a3t::Status::ok) << opened.error;
    EXPECT_EQ(opened.data.track.title, "My Track");
    EXPECT_TRUE(opened.data.track.artist.isEmpty());
    EXPECT_TRUE(opened.data.track.tags.empty()) << "a file without tags gets no tags key";
}

TEST_F(PrepareFixture, WorkDirsAreUniqueAndOwnerOnly)
{
    auto a = makeWorkDir(environment.tempRoot);
    auto b = makeWorkDir(environment.tempRoot);
    ASSERT_TRUE(a.has_value());
    ASSERT_TRUE(b.has_value());
    EXPECT_NE(*a, *b);
    EXPECT_TRUE(a->isAChildOf(environment.tempRoot));
    struct stat info {};
    ASSERT_EQ(stat(a->getFullPathName().toRawUTF8(), &info), 0);
    EXPECT_EQ(info.st_mode & 0777, 0700u);
    EXPECT_FALSE(makeWorkDir(root.getChildFile("no-such-folder")).has_value());
}

TEST_F(PrepareFixture, APredictableWorkDirLyingAroundIsNeverUsed)
{
    auto planted = environment.tempRoot.getChildFile("a3tunes-work");
    ASSERT_TRUE(planted.createDirectory().wasOk());
    ASSERT_EQ(run(), 0) << errors.str();
    EXPECT_FALSE(stemLibrary.isAChildOf(planted)) << stemLibrary.getFullPathName();
    const auto workDirName = stemLibrary.getRelativePathFrom(environment.tempRoot).upToFirstOccurrenceOf("/", false, false);
    EXPECT_TRUE(std::regex_match(workDirName.toStdString(), std::regex("a3tunes-[A-Za-z0-9]{6}")))
        << stemLibrary.getFullPathName();
}

TEST_F(PrepareFixture, NoWorkDirStopsBeforeTheSeparator)
{
    environment.tempRoot = root.getChildFile("no-such-folder");
    EXPECT_EQ(run(), 2);
    EXPECT_TRUE(noJobStarted());
    EXPECT_TRUE(errors.str().find("work") != std::string::npos) << errors.str();
}

TEST_F(PrepareFixture, AnOutThatIsAFileIsRefusedBeforeTheCost)
{
    ASSERT_TRUE(out.replaceWithText("not a folder"));
    for (const bool dryRun : {true, false})
    {
        options.dryRun = dryRun;
        errors.str({});
        progress.str({});
        EXPECT_EQ(run(), 2);
        EXPECT_TRUE(nothingSent());
        EXPECT_EQ(progress.str().find("min of audio"), std::string::npos) << progress.str();
        EXPECT_TRUE(errors.str().find("not a directory") != std::string::npos) << errors.str();
        EXPECT_EQ(out.loadFileAsString(), "not a folder");
    }
}

TEST_F(PrepareFixture, AnOutBelowAReadOnlyFolderIsRefusedBeforeTheCost)
{
    if (::geteuid() == 0)
        GTEST_SKIP() << "root writes anywhere";
    auto locked = root.getChildFile("locked");
    ASSERT_TRUE(locked.createDirectory().wasOk());
    ASSERT_EQ(::chmod(locked.getFullPathName().toRawUTF8(), 0555), 0);
    options.out = locked.getChildFile("new/out");
    for (const bool dryRun : {true, false})
    {
        options.dryRun = dryRun;
        errors.str({});
        progress.str({});
        EXPECT_EQ(run(), 2);
        EXPECT_TRUE(nothingSent());
        EXPECT_EQ(progress.str().find("min of audio"), std::string::npos) << progress.str();
        EXPECT_TRUE(errors.str().find(locked.getFullPathName().toStdString()) != std::string::npos) << errors.str();
        EXPECT_TRUE(errors.str().find("not writable") != std::string::npos) << errors.str();
    }
    EXPECT_FALSE(locked.getChildFile("new").exists());
    ::chmod(locked.getFullPathName().toRawUTF8(), 0755);
}

TEST_F(PrepareFixture, ANewOutSeveralLevelsBelowAWritableFolderWorks)
{
    options.out = root.getChildFile("a/b/out");
    ASSERT_EQ(run(), 0) << errors.str();
    EXPECT_TRUE(options.out.getChildFile("My Track.a3mkv").existsAsFile());
}

TEST_F(PrepareFixture, AnExistingOutputIsKeptWithoutForce)
{
    ASSERT_TRUE(out.createDirectory().wasOk());
    ASSERT_TRUE(output().replaceWithText("the old track"));

    EXPECT_EQ(run(), 2);
    EXPECT_EQ(output().loadFileAsString(), "the old track");
    EXPECT_TRUE(nothingSent());
    EXPECT_TRUE(errors.str().find("--force") != std::string::npos) << errors.str();
}

TEST_F(PrepareFixture, ForceReplacesAnExistingOutput)
{
    ASSERT_TRUE(out.createDirectory().wasOk());
    ASSERT_TRUE(output().replaceWithText("the old track"));
    options.force = true;

    ASSERT_EQ(run(), 0) << errors.str();
    EXPECT_TRUE(a3t::verifyTrack(output()).ok);
}

TEST_F(PrepareFixture, AFailingBeatTrackerLeavesNothingAndNoToken)
{
    separatorFails = true;
    EXPECT_EQ(run(), 2);
    expectNothingLeft();
    expectNoToken();
    EXPECT_TRUE(errors.str().find("gpu_out_of_memory") != std::string::npos) << errors.str();
}

TEST_F(PrepareFixture, AStemAdderThatRefusesKeepsThePaidStems)
{
    adderFails = true;
    EXPECT_EQ(run(), prepareStemsMissing);
    expectStemsKept("stems");
    EXPECT_TRUE(errors.str().find("do not fit") != std::string::npos) << errors.str();
}

TEST_F(PrepareFixture, StemsOfTheWrongLengthAreRefusedAndKept)
{
    stemKind = StemKind::tooShort; // addStems refuses stems a second shorter than the original
    EXPECT_EQ(run(), prepareStemsMissing);
    expectStemsKept("stems");
    EXPECT_TRUE(errors.str().find("frames long") != std::string::npos) << errors.str();
}

TEST_F(PrepareFixture, AnInterruptBeforeTheStemsGoInKeepsThePaidStems)
{
    environment.seams.onStage = [](const juce::String& stage) {
        if (stage == "stems")
            requestInterrupt(); // as SIGINT would, as the stems are about to go in
    };
    EXPECT_EQ(run(), prepareStemsMissing);
    expectStemsKept("stems");
    EXPECT_TRUE(errors.str().find("interrupted") != std::string::npos) << errors.str();
}

// ---- stage 1's enrich step ---------------------------------------------------------------------------



namespace
{
// MusicBrainz and Discogs as the enrich step sees them: the answers of a table, every request noted.
struct LookupWeb : HttpTransport
{
    std::vector<std::string>& urls;
    explicit LookupWeb(std::vector<std::string>& seen) : urls(seen) {}

    HttpResponse send(const HttpRequest& request) override
    {
        urls.push_back(request.url);
        HttpResponse r;
        r.status = 200;
        if (request.url.find("/ws/2/recording?") != std::string::npos)
            r.body = R"({"recordings":[{"id":"11111111-1111-1111-1111-111111111111","score":100}]})";
        else if (request.url.find("/ws/2/recording/") != std::string::npos)
            r.body = R"({"id":"11111111-1111-1111-1111-111111111111","releases":[{"title":"Test Album"}]})";
        else
            r.body = R"({"results":[{"id":1,"title":"Test Artist - Test Album","year":"2019","style":["Techno"],
                         "label":["Test Label"]}]})";
        return r;
    }
};
} // namespace

// The chain's last step: no Discogs token is a note, never a failed prepare.
TEST_F(PrepareFixture, WithoutADiscogsTokenTheSetIsFinishedAndOneHintSaysSo)
{
    std::vector<std::string> urls;
    environment.seams.makeLookupTransport = [&urls] { return std::make_unique<LookupWeb>(urls); };
    environment.seams.lookupWait = [](int) {};
    ASSERT_EQ(run(), 0) << errors.str() << progress.str();
    const auto text = progress.str();
    const std::string hint = "no Discogs token: metadata not looked up";
    const auto at = text.find(hint);
    EXPECT_NE(at, std::string::npos) << text;
    EXPECT_EQ(text.find(hint, at + 1), std::string::npos) << "once: " << text;
    EXPECT_EQ(text.find("not enriched"), std::string::npos) << text;
    EXPECT_TRUE(urls.empty());
    EXPECT_TRUE(analyzestore::read(a3t::openTrack(output()).data).has_value()) << "the analysis stays";
}

TEST_F(PrepareFixture, WithADiscogsTokenTheSetGetsItsMetadataAndTags)
{
    const auto named = input.getSiblingFile("Test Artist - Test Title.wav");
    ASSERT_TRUE(input.copyFileTo(named));
    options.input = named;
    environment.variables.set("DISCOGS_TOKEN", "dg-PrepareSecret-91c");
    std::vector<std::string> urls;
    environment.seams.makeLookupTransport = [&urls] { return std::make_unique<LookupWeb>(urls); };
    environment.seams.lookupWait = [](int) {};
    ASSERT_EQ(run(), 0) << errors.str() << progress.str();
    const auto track = a3t::openTrack(out.getChildFile("Test Artist - Test Title.a3mkv")).data.track;
    EXPECT_EQ(track.label, "Test Label");
    EXPECT_EQ(track.album, "Test Album");
    EXPECT_EQ(track.genre, "Techno");
    EXPECT_TRUE(track.myTags.contains("Techno")) << track.myTags.joinIntoString("|");
    EXPECT_NE(progress.str().find("Test Artist - Test Title.a3mkv: metadata: "), std::string::npos) << progress.str();
    EXPECT_EQ(progress.str().find("dg-PrepareSecret-91c"), std::string::npos);
    EXPECT_FALSE(urls.empty());
}

TEST_F(PrepareFixture, NoEnrichSkipsTheStep)
{
    options.enrich = false;
    environment.variables.set("DISCOGS_TOKEN", "dg-PrepareSecret-91c");
    std::vector<std::string> urls;
    environment.seams.makeLookupTransport = [&urls] { return std::make_unique<LookupWeb>(urls); };
    environment.seams.lookupWait = [](int) {};
    ASSERT_EQ(run(), 0) << errors.str() << progress.str();
    EXPECT_TRUE(urls.empty());
    EXPECT_EQ(progress.str().find("enriched"), std::string::npos) << progress.str();
    EXPECT_EQ(progress.str().find("metadata: "), std::string::npos) << progress.str();
}


// ---- the key step in the one upload ------------------------------------------------------------------------

namespace
{
// Answers 8A (Am), or throws; tells a waiting test when it was asked. Runs on the key step's own thread.
struct SignallingDetector : keydetect::KeyDetector
{
    bool throws = false;
    std::atomic<int> calls{0};
    std::atomic<size_t> samplesSeen{0};
    std::promise<void> asked;
    std::shared_future<void> wasAsked = asked.get_future().share();

    std::optional<keydetect::Key> detect(const std::vector<float>& mono, double) override
    {
        samplesSeen = mono.size();
        if (calls++ == 0)
            asked.set_value();
        if (throws)
            throw std::runtime_error("the detector fell over");
        return keydetect::keyOfIndex(1); // A minor
    }
};

struct PrepareKey : PrepareFixture
{
    std::shared_ptr<SignallingDetector> detector = std::make_shared<SignallingDetector>();

    void SetUp() override
    {
        PrepareFixture::SetUp();
        environment.seams.key = analyzekey::Place{true, detector};
    }

    std::optional<a3t::Key> keyOf(const juce::File& file) const { return a3t::openTrack(file).data.analysis.key; }
};
} // namespace

// The detector hears the input itself while the server works: it is asked before the job's grid is in, so before
// stage 1 writes the set; the key is in the set when stage 1 is done and stays through stage 2.
TEST_F(PrepareKey, TheKeyIsFoundFromTheInputWhileTheServerWorksAndWrittenInStageOne)
{
    bool askedDuringTheJob = false;
    bool keyBeforeTheStems = false;
    bool sawStems = false;
    service().before = [&](const SimRequest& request, int) -> std::optional<SimResponse> {
        const bool poll = request.method == "GET" && request.path.rfind("/v1/jobs/", 0) == 0;
        if (poll && !askedDuringTheJob && !output().exists())
            askedDuringTheJob = detector->wasAsked.wait_for(std::chrono::seconds(10)) == std::future_status::ready;
        if (!sawStems && request.path.find("/stems/") != std::string::npos)
        {
            sawStems = true;
            const auto key = keyOf(output());
            keyBeforeTheStems = key.has_value() && key->camelot == "8A";
        }
        return std::nullopt;
    };
    ASSERT_EQ(run(), 0) << errors.str() << progress.str();
    EXPECT_TRUE(askedDuringTheJob) << "detected beside the job, before stage 1's write";
    EXPECT_TRUE(keyBeforeTheStems) << "written by stage 1";
    EXPECT_EQ(detector->calls.load(), 1);
    EXPECT_GE(detector->samplesSeen.load(), (size_t)(44100 * (trackSeconds - 1))) << "the whole input, as one channel";
    const auto after = a3t::openTrack(output());
    EXPECT_EQ(after.layout.audioTracks, 5);
    ASSERT_TRUE(after.data.analysis.key.has_value()) << "stage 2 keeps it";
    EXPECT_EQ(after.data.analysis.key->camelot, "8A");
    EXPECT_EQ(after.data.analysis.key->musical, "Am");
    EXPECT_NE(progress.str().find("My Track.a3mkv: key: 8A (Am)"), std::string::npos) << progress.str();
}

// The enrich step comes after the key: it sees the set with its key.
TEST_F(PrepareKey, TheKeyIsInTheSetBeforeTheEnrichStep)
{
    bool enrichSawTheKey = false;
    environment.seams.onEnriched = [&](const enrichset::Enriched&) { enrichSawTheKey = keyOf(output()).has_value(); };
    ASSERT_EQ(run(), 0) << errors.str();
    EXPECT_TRUE(enrichSawTheKey);
    const auto text = progress.str();
    const auto keyLine = text.find("key: 8A (Am)");
    const auto enrichHint = text.find("no Discogs token");
    ASSERT_NE(keyLine, std::string::npos) << text;
    ASSERT_NE(enrichHint, std::string::npos) << text;
    EXPECT_LT(keyLine, enrichHint) << text;
}

// A key the set holds by the time the detection is done (the input's tags, the DJ in the library) is never replaced.
TEST_F(PrepareKey, AKeyTheSetHoldsStays)
{
    environment.seams.placeSet = [](const juce::File& written, juce::String&) -> std::optional<juce::File> {
        auto opened = a3t::openTrack(written);
        auto data = opened.data;
        data.analysis.key = a3t::Key{"5A", "Cm", 1.0, {}};
        data.revision = opened.data.revision + 1;
        EXPECT_TRUE(a3t::rewriteMetadata(written, data).ok);
        return written;
    };
    ASSERT_EQ(run(), 0) << errors.str();
    const auto key = keyOf(output());
    ASSERT_TRUE(key.has_value());
    EXPECT_EQ(key->camelot, "5A");
    EXPECT_EQ(progress.str().find("key: 8A"), std::string::npos) << progress.str();
}

// A detector that fails is a line: stage 1, the stems and the 3D events all go on.
TEST_F(PrepareKey, ADetectorThatThrowsFailsNothing)
{
    detector->throws = true;
    ASSERT_EQ(run(), 0) << errors.str();
    const auto after = a3t::openTrack(output());
    EXPECT_EQ(after.layout.audioTracks, 5);
    EXPECT_FALSE(after.data.analysis.key.has_value());
    EXPECT_NE(progress.str().find("key not detected: the detector fell over"), std::string::npos) << progress.str();
    EXPECT_NE(progress.str().find("3D events: "), std::string::npos) << progress.str();
}

TEST_F(PrepareKey, NoKeySkipsTheStep)
{
    options.key = false;
    ASSERT_EQ(run(), 0) << errors.str();
    EXPECT_EQ(detector->calls.load(), 0);
    EXPECT_FALSE(keyOf(output()).has_value());
}

// A failed job before the grid writes no set: the detection that ran is dropped, nothing is left behind.
TEST_F(PrepareKey, AJobThatFailsBeforeTheGridWritesNoKeyAnywhere)
{
    separatorFails = true;
    EXPECT_EQ(run(), 2) << errors.str();
    EXPECT_FALSE(output().exists());
}

// The set taken up again for its stems is not keyed here: its stage 1 ran before.
TEST_F(PrepareKey, ASetTakenUpForItsStemsIsNotKeyedAgain)
{
    service().jobFailures = {{"separation_failed", false}};
    EXPECT_EQ(run(), prepareStemsMissing) << errors.str();
    ASSERT_EQ(keyOf(output())->camelot, "8A");
    const int before = detector->calls.load();
    ASSERT_EQ(run(), 0) << errors.str();
    EXPECT_EQ(detector->calls.load(), before);
    EXPECT_EQ(keyOf(output())->camelot, "8A");
}

TEST_F(PrepareFixture, TheWholeChainNeedsNoPythonAndNoFfmpeg)
{
    // Nothing on PATH and an empty --tools-dir: grid, events and cues are made in-process or not at all.
    const auto emptyBin = root.getChildFile("empty-bin");
    ASSERT_TRUE(emptyBin.createDirectory().wasOk());
    PathGuard path(emptyBin.getFullPathName());
    ASSERT_EQ(run(), 0) << errors.str();
    EXPECT_TRUE(runner.calls.empty()) << "no program runs at all";
}

TEST_F(PrepareWithSeparatorTool, RunsTheProgramWithTheModalTokenAndRecordsTheVenvVersion)
{
    ASSERT_TRUE(environment.home.getChildFile(".local/share/a3-tunes/separator/a3tunes-separator-version")
                    .replaceWithText("v03.3-2-gabc1234\n"));
    ASSERT_EQ(run(), 0) << errors.str();
    expectNoToken();
    EXPECT_TRUE(a3t::verifyTrack(output()).ok) << a3t::verifyTrack(output()).error;
    auto opened = a3t::openTrack(output());
    ASSERT_TRUE(opened.data.stemSource.has_value());
    EXPECT_EQ(opened.data.stemSource->separatorVersion, juce::String("v03.3-2-gabc1234"));
    ASSERT_EQ(runner.calls.size(), 1u);
    EXPECT_EQ(runner.calls[0].exe.getFileName(), "stemseparator");
    EXPECT_EQ(separatorEnvironment["MODAL_TOKEN_SECRET"], tokenSecret) << "the token reaches the separator by environment";
    EXPECT_TRUE(endpointsGiven.empty()) << "the server is not asked";
    EXPECT_TRUE(stemLibrary.isAChildOf(environment.tempRoot)) << stemLibrary.getFullPathName();
    EXPECT_TRUE(progress.str().find("0.3 min of audio, set space4") != std::string::npos) << progress.str();
}

TEST_F(PrepareWithSeparatorTool, ASeparatorFromToolsDirHasNoRecordedVersion)
{
    ASSERT_TRUE(environment.home.getChildFile(".local").deleteRecursively());
    ASSERT_TRUE(makeExecutable(toolsDir.getChildFile("stemseparator")));
    ASSERT_EQ(run(), 0) << errors.str();
    auto opened = a3t::openTrack(output());
    ASSERT_TRUE(opened.data.stemSource.has_value());
    EXPECT_FALSE(opened.data.stemSource->separatorVersion.has_value());
}

TEST_F(PrepareWithSeparatorTool, AMissingSeparatorStopsBeforeAnything)
{
    ASSERT_TRUE(environment.home.getChildFile(".local").deleteRecursively());
    EXPECT_EQ(run(), 2);
    EXPECT_TRUE(runner.calls.empty());
    EXPECT_TRUE(errors.str().find("stemseparator") != std::string::npos) << errors.str();
    EXPECT_TRUE(errors.str().find("a3tunes setup") != std::string::npos) << errors.str();
    EXPECT_TRUE(errors.str().find("--tools-dir") != std::string::npos) << errors.str();
    EXPECT_TRUE(errors.str().find("PATH") != std::string::npos) << errors.str();
}

TEST_F(PrepareWithSeparatorTool, NoModalTokenStopsBeforeAnything)
{
    environment.variables.clear();
    EXPECT_EQ(run(), 2);
    EXPECT_TRUE(runner.calls.empty());
    EXPECT_TRUE(errors.str().find("token") != std::string::npos) << errors.str();
    expectNothingLeft();
}

TEST_F(PrepareFixture, NoTokenStopsBeforeAnything)
{
    environment.variables.clear();
    EXPECT_EQ(run(), 2);
    EXPECT_TRUE(nothingSent());
    EXPECT_TRUE(endpointsGiven.empty());
    EXPECT_TRUE(errors.str().find("a3tunes token set") != std::string::npos) << errors.str();
    expectNothingLeft();
}

TEST_F(PrepareFixture, ADryRunPrintsTheCostAndTouchesNothing)
{
    options.dryRun = true;
    environment.variables.clear();
    ASSERT_TRUE(separationEndpointFile(environment.home).deleteFile());
    ASSERT_TRUE(toolsDir.deleteRecursively());

    EXPECT_EQ(run(), 0) << errors.str();
    EXPECT_TRUE(nothingSent());
    EXPECT_TRUE(endpointsGiven.empty());
    EXPECT_FALSE(out.exists());
    EXPECT_TRUE(progress.str().find("0.3 min of audio, set space4") != std::string::npos) << progress.str();
}

TEST_F(PrepareFixture, ATrackOverTwentyMinutesIsRefusedBeforeAnyUpload)
{
    // Mono 16 bit keeps the file small; the length is what counts.
    ASSERT_TRUE(testaudio::write(input, longestTrackSeconds + 1.0, {44100.0, 1, 16, false},
                                 [](int, juce::int64) { return 0.0f; }));
    EXPECT_EQ(run(), 2);
    EXPECT_TRUE(nothingSent());
    EXPECT_TRUE(errors.str().find("20 min") != std::string::npos) << errors.str();
}

TEST_F(PrepareFixture, AnUnsupportedFormatIsRefusedByName)
{
    options.input = root.getChildFile("music/My Track.mp3");
    ASSERT_TRUE(options.input.replaceWithText("ID3"));
    EXPECT_EQ(run(), 2);
    EXPECT_TRUE(nothingSent());
    EXPECT_TRUE(errors.str().find(".mp3") != std::string::npos) << errors.str();
}

TEST_F(PrepareFixture, A48kHzInputIsRefusedBeforeAnyUpload)
{
    // The separator resamples to 44.1 kHz with its own rounding of the length, which the writer's
    // exact length check would refuse after the paid separation for about half of all tracks.
    ASSERT_TRUE(testaudio::writeGrooveMix(input, trackSeconds, {48000.0, 2, 24, false}));
    EXPECT_EQ(run(), 2);
    EXPECT_TRUE(nothingSent());
    EXPECT_FALSE(out.exists());
    EXPECT_TRUE(errors.str().find("48000 Hz") != std::string::npos) << errors.str();
    EXPECT_TRUE(errors.str().find("44.1 kHz") != std::string::npos) << errors.str();
    EXPECT_EQ(progress.str().find("min of audio"), std::string::npos) << "refused before the cost line";
}

TEST_F(PrepareFixture, MoreThanTwoChannelsAreRefusedBeforeAnyUpload)
{
    ASSERT_TRUE(testaudio::writeGrooveMix(input, trackSeconds, {44100.0, 3, 24, false}));
    EXPECT_EQ(run(), 2);
    EXPECT_TRUE(nothingSent());
    EXPECT_FALSE(out.exists());
    EXPECT_TRUE(errors.str().find("3 channels") != std::string::npos) << errors.str();
}

TEST_F(PrepareFixture, AMono16BitInputAt44kHzBecomesA24BitTrack)
{
    ASSERT_TRUE(testaudio::writeGrooveMix(input, trackSeconds, {44100.0, 1, 16, false}));
    ASSERT_EQ(run(), 0) << errors.str();
    auto track0 = a3t::probeAudio(output(), 0);
    ASSERT_TRUE(track0.has_value());
    EXPECT_EQ(track0->codecName, "flac");
    EXPECT_EQ(track0->sampleRate, 44100);
    EXPECT_EQ(track0->bitDepth, 24);
    EXPECT_EQ(track0->channels, 1);
}

TEST_F(PrepareFixture, AnOutputThatAppearsDuringTheRunIsKeptWithoutForce)
{
    environment.seams.onStage = [this](const juce::String& stage) {
        if (stage == "grid")
        {
            out.createDirectory();
            output().replaceWithText("someone else's track");
        }
    };
    EXPECT_EQ(run(), 2);
    EXPECT_EQ(output().loadFileAsString(), "someone else's track");
    EXPECT_TRUE(errors.str().find("--force") != std::string::npos) << errors.str();
    EXPECT_TRUE(filesBelow(environment.tempRoot).isEmpty()) << listing(environment.tempRoot);
    EXPECT_TRUE(keptFolders().isEmpty()) << "stopped before any stem was fetched";
    EXPECT_EQ(sim->deletedJobs().size(), 1u) << "the job is deleted";
}

TEST_F(PrepareFixture, AnInterruptAfterTheSeparationKeepsThePaidStems)
{
    interruptAfterSeparation = true;
    EXPECT_EQ(run(), prepareStemsMissing);
    expectStemsKept("stems");
    EXPECT_TRUE(errors.str().find("interrupted") != std::string::npos) << errors.str();
}

TEST_F(PrepareFixture, ASuccessKeepsNothingExtra)
{
    ASSERT_EQ(run(), 0) << errors.str();
    EXPECT_TRUE(keptFolders().isEmpty()) << listing(keptRoot());
}

TEST_F(PrepareFixture, ADryRunWithAnExistingOutputStillPrintsTheCost)
{
    ASSERT_TRUE(out.createDirectory().wasOk());
    ASSERT_TRUE(output().replaceWithText("the old track"));
    options.dryRun = true;

    EXPECT_EQ(run(), 0) << errors.str();
    EXPECT_TRUE(progress.str().find("min of audio") != std::string::npos) << progress.str();
    EXPECT_TRUE(errors.str().find("exists") != std::string::npos) << errors.str();
    EXPECT_EQ(output().loadFileAsString(), "the old track");
}

TEST_F(PrepareFixture, AnInterruptStopsTheRunAndLeavesNothing)
{
    interruptDuringSeparation = true;
    EXPECT_EQ(run(), 2);
    expectNothingLeft();
    EXPECT_TRUE(errors.str().find("interrupted") != std::string::npos) << errors.str();
    ASSERT_EQ(sim->deletedJobs().size(), 1u) << "the stop deletes the job on the server";
    EXPECT_EQ(sim->requests().back().method, "DELETE") << "nothing is asked after the stop";
}

// The GUI's job stops prepare through its own flag, not the process's Ctrl-C.
TEST_F(PrepareFixture, TheStopSeamStopsTheRunAsCtrlCDoes)
{
    std::atomic<bool> stop{false};
    environment.seams.shouldStop = [&stop] { return stop.load(); };
    service().before = [&stop](const SimRequest& request, int) -> std::optional<SimResponse> {
        if (request.method == "GET" && request.path.rfind("/v1/jobs/", 0) == 0
            && request.path.find("/stems/") == std::string::npos)
            stop = true; // the Cancel key, while the server separates
        return std::nullopt;
    };
    EXPECT_EQ(run(), 2);
    EXPECT_FALSE(interruptRequested()) << "the process's flag is not the job's";
    expectNothingLeft();
    EXPECT_TRUE(errors.str().find("interrupted") != std::string::npos) << errors.str();
    ASSERT_EQ(sim->deletedJobs().size(), 1u) << "the stop deletes the job on the server";
    EXPECT_EQ(sim->requests().back().method, "DELETE") << "nothing is asked after the stop";
}

TEST_F(PrepareFixture, TheStopSeamAfterTheSeparationKeepsThePaidStems)
{
    std::atomic<bool> stop{false};
    environment.seams.shouldStop = [&stop] { return stop.load(); };
    PrepareFailure failure;
    environment.seams.onFailure = [&failure](const PrepareFailure& f) { failure = f; };
    service().after = [&stop](const SimRequest& request, int, SimResponse&) {
        if (request.method == "DELETE")
            stop = true;
    };
    EXPECT_EQ(run(), prepareStemsMissing);
    expectStemsKept("stems");
    EXPECT_TRUE(failure.stopped);
    ASSERT_EQ(keptFolders().size(), 1);
    EXPECT_EQ(failure.keptStems, keptFolders()[0]);
}

TEST_F(PrepareFixture, AFailureIsReportedWithTheServersCodeAndNoToken)
{
    const juce::String wrong = "sep-NotTheServersToken-11";
    environment.variables.set(separationTokenEnvironmentKey, wrong);
    int calls = 0;
    PrepareFailure failure;
    environment.seams.onFailure = [&](const PrepareFailure& f) {
        ++calls;
        failure = f;
    };
    EXPECT_EQ(run(), 2);
    EXPECT_EQ(calls, 1);
    EXPECT_EQ(failure.serviceCode, "unauthorized");
    EXPECT_FALSE(failure.stopped);
    EXPECT_TRUE(failure.message.isNotEmpty());
    EXPECT_FALSE(failure.message.contains(wrong)) << failure.message;
    EXPECT_EQ(failure.keptStems, juce::File());
}

TEST_F(PrepareFixture, AFailedJobOnTheServerReportsItsCode)
{
    separatorFails = true;
    PrepareFailure failure;
    environment.seams.onFailure = [&failure](const PrepareFailure& f) { failure = f; };
    EXPECT_EQ(run(), 2);
    EXPECT_EQ(failure.serviceCode, "gpu_out_of_memory");
}

TEST_F(PrepareFixture, ALocalRefusalHasNoServiceCode)
{
    options.input = root.getChildFile("missing.wav");
    PrepareFailure failure;
    bool called = false;
    environment.seams.onFailure = [&](const PrepareFailure& f) {
        called = true;
        failure = f;
    };
    EXPECT_EQ(run(), 2);
    EXPECT_TRUE(called);
    EXPECT_TRUE(failure.serviceCode.isEmpty());
    EXPECT_TRUE(failure.message.isNotEmpty());
}

TEST_F(PrepareFixture, ASuccessReportsNoFailure)
{
    bool called = false;
    environment.seams.onFailure = [&called](const PrepareFailure&) { called = true; };
    ASSERT_EQ(run(), 0) << errors.str();
    EXPECT_FALSE(called);
}

// The program itself, as a user would run it: no token anywhere, no tool on PATH.
TEST_F(PrepareFixture, DryRunContractOfTheProgram)
{
    auto emptyHome = root.getChildFile("empty-home");
    ASSERT_TRUE(emptyHome.createDirectory().wasOk());
    ProcessToolRunner process;
    auto result = process.run(juce::File("/usr/bin/env"),
                              {"-i", "HOME=" + emptyHome.getFullPathName(), "PATH=/nonexistent", A3TUNES_PATH,
                               "prepare", input.getFullPathName(), "--out", out.getFullPathName(), "--dry-run"},
                              {}, 30000);
    EXPECT_EQ(result.exitCode, 0) << result.err;
    EXPECT_TRUE(result.out.contains("0.3 min of audio, set space4")) << result.out;
    EXPECT_FALSE(out.exists());
}

// ---- keeping the paid stems: the hard cases ------------------------------------------------

namespace
{
juce::Array<juce::File> workDirsIn(const juce::File& tempRoot)
{
    return tempRoot.findChildFiles(juce::File::findDirectories, false, "a3tunes-*", juce::File::FollowSymlinks::no);
}
} // namespace

TEST_F(PrepareFixture, AStemThatCannotBeMovedStaysInTheWorkDirAndIsNamed)
{
    adderFails = true; // stage 2 fails after the separation
    environment.seams.moveFile = [](const juce::File& from, const juce::File& to) {
        return to.getFileName().contains(" - 3 - ") ? false : moveStem(from, to);
    };
    EXPECT_EQ(run(), prepareStemsMissing);

    const auto kept = keptFolders();
    ASSERT_EQ(kept.size(), 1) << listing(keptRoot());
    EXPECT_EQ(kept[0].findChildFiles(juce::File::findFiles, false, "*.flac").size(), 3) << listing(kept[0]);

    const auto work = workDirsIn(environment.tempRoot);
    ASSERT_EQ(work.size(), 1) << "the work dir must stay: " << listing(environment.tempRoot);
    EXPECT_EQ(work[0].findChildFiles(juce::File::findFiles, true, "3 - music.flac").size(), 1) << listing(work[0]);

    const auto incomplete = "INCOMPLETE: stems 3 were not moved, still in " + work[0].getFullPathName();
    EXPECT_TRUE(errors.str().find(incomplete.toStdString()) != std::string::npos) << errors.str();
    EXPECT_TRUE(kept[0].getChildFile("kept.txt").loadFileAsString().contains(incomplete));
}

TEST_F(PrepareFixture, NoKeptFolderLeavesTheWorkDirAndSaysWhere)
{
    adderFails = true;
    ASSERT_TRUE(keptRoot().getParentDirectory().createDirectory().wasOk());
    ASSERT_TRUE(keptRoot().replaceWithText("a file where the kept folder should be"));
    EXPECT_EQ(run(), prepareStemsMissing);

    const auto work = workDirsIn(environment.tempRoot);
    ASSERT_EQ(work.size(), 1) << listing(environment.tempRoot);
    EXPECT_EQ(work[0].findChildFiles(juce::File::findFiles, true, "? - *.flac").size(), 4) << listing(work[0]);
    EXPECT_TRUE(errors.str().find("INCOMPLETE") != std::string::npos) << errors.str();
    EXPECT_TRUE(errors.str().find(work[0].getFullPathName().toStdString()) != std::string::npos) << errors.str();
}

TEST_F(PrepareFixture, AMoveThatThrowsLeavesTheUnmovedStemsInTheWorkDir)
{
    adderFails = true;
    environment.seams.moveFile = [](const juce::File& from, const juce::File& to) -> bool {
        if (to.getFileName().contains(" - 2 - "))
            throw std::runtime_error("disk gone");
        return moveStem(from, to);
    };
    EXPECT_EQ(run(), prepareStemsMissing);

    const auto work = workDirsIn(environment.tempRoot);
    ASSERT_EQ(work.size(), 1) << "unmoved paid stems were deleted: " << listing(environment.tempRoot);
    for (const auto* name : {"2 - tops.flac", "3 - music.flac", "4 - vocals.flac"})
        EXPECT_EQ(work[0].findChildFiles(juce::File::findFiles, true, name).size(), 1) << name << ": " << listing(work[0]);
    EXPECT_TRUE(errors.str().find("INCOMPLETE") != std::string::npos) << errors.str();
    EXPECT_TRUE(errors.str().find(work[0].getFullPathName().toStdString()) != std::string::npos) << errors.str();
}

TEST_F(PrepareFixture, AThrowWhileMakingTheKeptFolderLeavesTheWorkDir)
{
    adderFails = true;
    environment.seams.onStage = [](const juce::String& stage) {
        if (stage == "keep")
            throw std::bad_alloc();
    };
    EXPECT_EQ(run(), prepareStemsMissing);

    const auto work = workDirsIn(environment.tempRoot);
    ASSERT_EQ(work.size(), 1) << listing(environment.tempRoot);
    EXPECT_EQ(work[0].findChildFiles(juce::File::findFiles, true, "? - *.flac").size(), 4) << listing(work[0]);
    EXPECT_TRUE(errors.str().find("INCOMPLETE") != std::string::npos) << errors.str();
    EXPECT_TRUE(errors.str().find(work[0].getFullPathName().toStdString()) != std::string::npos) << errors.str();
}

TEST_F(PrepareFixture, AnExceptionInAStageKeepsTheStems)
{
    environment.seams.onStage = [](const juce::String& stage) {
        if (stage == "stems")
            throw std::runtime_error("boom in the stems stage");
    };
    EXPECT_EQ(run(), prepareStemsMissing);
    expectStemsKept("stems");
    EXPECT_TRUE(errors.str().find("boom in the stems stage") != std::string::npos) << errors.str();
}

TEST_F(PrepareFixture, AnExceptionInStageOneStopsTheJobAndLeavesNothing)
{
    environment.seams.onStage = [](const juce::String& stage) {
        if (stage == "write")
            throw std::runtime_error("boom in the write stage");
    };
    EXPECT_EQ(run(), 2);
    expectNothingLeft();
    EXPECT_TRUE(errors.str().find("boom in the write stage") != std::string::npos) << errors.str();
}

TEST_F(PrepareFixture, AnUnknownExceptionInAStageKeepsTheStems)
{
    environment.seams.onStage = [](const juce::String& stage) {
        if (stage == "stems")
            throw 42;
    };
    EXPECT_EQ(run(), prepareStemsMissing);
    expectStemsKept("stems");
    EXPECT_TRUE(errors.str().find("unexpected error") != std::string::npos) << errors.str();
}

TEST_F(PrepareFixture, WithoutAUsableHomeTheStemsAreKeptInTheTempDir)
{
    adderFails = true;
    environment.home = juce::File();
    options.endpoint = serverUrl; // no home, no stored server
    EXPECT_EQ(run(), prepareStemsMissing);

    const auto kept = environment.tempRoot.findChildFiles(juce::File::findDirectories, false, "a3tunes-kept-*");
    ASSERT_EQ(kept.size(), 1) << listing(environment.tempRoot);
    EXPECT_EQ(kept[0].findChildFiles(juce::File::findFiles, false, "*.flac").size(), 4) << listing(kept[0]);
    struct stat info {};
    ASSERT_EQ(stat(kept[0].getFullPathName().toRawUTF8(), &info), 0);
    EXPECT_EQ(info.st_mode & 0777, 0700u);
    EXPECT_EQ(workDirsIn(environment.tempRoot).size(), 1) << "only the kept folder: " << listing(environment.tempRoot);
    EXPECT_TRUE(errors.str().find(kept[0].getFullPathName().toStdString()) != std::string::npos) << errors.str();
}

TEST_F(PrepareFixture, ALongTitleIsCutToEightyBytesInTheKeptFolderName)
{
    adderFails = true;
    juce::String title;
    // 120 bytes: past the kept folder's 80, short enough for the set's own file name and its writer's temporaries.
    for (int i = 0; i < 40; ++i)
        title += juce::String::charToString((juce::juce_wchar)0x97f3); // 3 bytes each
    options.input = root.getChildFile("music/" + title + ".wav");
    ASSERT_TRUE(input.copyFileTo(options.input));
    EXPECT_EQ(run(), prepareStemsMissing) << errors.str();

    const auto kept = keptFolders();
    ASSERT_EQ(kept.size(), 1) << listing(keptRoot());
    const auto name = kept[0].getFileName();
    const auto titlePart = name.fromFirstOccurrenceOf("-", false, false).fromFirstOccurrenceOf("-", false, false)
                               .upToLastOccurrenceOf("-", false, false);
    EXPECT_LE((int)titlePart.getNumBytesAsUTF8(), 80) << name;
    EXPECT_EQ(titlePart, title.substring(0, 26)) << name; // 26 x 3 = 78 bytes, cut on a character
    EXPECT_EQ(kept[0].findChildFiles(juce::File::findFiles, false, "*.flac").size(), 4) << listing(kept[0]);
}

TEST_F(PrepareFixture, TwoFailedRunsOfOneTrackKeepTwoFolders)
{
    adderFails = true;
    EXPECT_EQ(run(), prepareStemsMissing);
    EXPECT_EQ(run(), prepareStemsMissing);
    EXPECT_EQ(keptFolders().size(), 2) << listing(keptRoot());
}

TEST(TruncateUtf8, CutsOnACharacterBoundary)
{
    const auto text = juce::String::fromUTF8("ab\xc3\xa9\xe9\x9f\xb3"); // a b é 音: 1+1+2+3 bytes
    EXPECT_EQ(truncateUtf8(text, 7), text);
    EXPECT_EQ(truncateUtf8(text, 6), juce::String::fromUTF8("ab\xc3\xa9"));
    EXPECT_EQ(truncateUtf8(text, 3), "ab");
    EXPECT_EQ(truncateUtf8(text, 0), "");
}

namespace
{
struct MoveStemFixture : ::testing::Test
{
    juce::TemporaryFile temp;
    juce::File root, source;
    void SetUp() override
    {
        root = temp.getFile();
        ASSERT_TRUE(root.createDirectory().wasOk());
        source = root.getChildFile("1 - low.flac");
        ASSERT_TRUE(source.replaceWithText(juce::String::repeatedString("stem data ", 100000)));
    }
    void TearDown() override { root.deleteRecursively(); }
};

dev_t deviceOf(const juce::File& f)
{
    struct stat info {};
    return stat(f.getFullPathName().toRawUTF8(), &info) == 0 ? info.st_dev : 0;
}
} // namespace

TEST_F(MoveStemFixture, MovesWithinOneFileSystem)
{
    const auto before = source.loadFileAsString();
    auto target = root.getChildFile("kept/1 - low.flac");
    ASSERT_TRUE(target.getParentDirectory().createDirectory().wasOk());
    ASSERT_TRUE(moveStem(source, target));
    EXPECT_FALSE(source.exists());
    EXPECT_EQ(target.loadFileAsString(), before);
}

TEST_F(MoveStemFixture, MovesAcrossFileSystems)
{
    auto diskDir = juce::File(A3TUNES_TEST_DISK_DIR).getNonexistentChildFile("move-stem-test", "");
    ASSERT_TRUE(diskDir.createDirectory().wasOk());
    if (deviceOf(diskDir) == deviceOf(root))
    {
        diskDir.deleteRecursively();
        GTEST_SKIP() << "the build dir and the temp dir share a file system here";
    }
    const auto before = source.loadFileAsString();
    auto target = diskDir.getChildFile("1 - low.flac");
    const auto moved = moveStem(source, target);
    const auto after = target.loadFileAsString();
    diskDir.deleteRecursively();
    ASSERT_TRUE(moved);
    EXPECT_FALSE(source.exists());
    EXPECT_EQ(after, before);
}

TEST_F(MoveStemFixture, AFailedMoveLeavesTheSource)
{
    EXPECT_FALSE(moveStem(source, root.getChildFile("no-such-folder/1 - low.flac")));
    EXPECT_TRUE(source.existsAsFile());
}

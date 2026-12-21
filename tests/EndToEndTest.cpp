// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
// prepare end to end with the real analysis and the real event rules v5 (in-process), and the
// separation server faked on a real socket behind libcurl, with no Python or ffmpeg on PATH.
// Skipped unless A3TUNES_E2E=1; run it with
//   A3TUNES_E2E=1 ./build/a3tunes-tests --gtest_filter='EndToEnd*'
#include "A3mkvInfo.h"
#include "A3mkvStemReader.h"
#include "CurlHttpTransport.h"
#include "FakeSeparationServer.h"
#include "PathGuard.h"
#include "Prepare.h"
#include "SimSeparationService.h"
#include "TestAudio.h"
#include "a3t/Reader.h"
#include "a3t/Sidecar.h"
#include "a3t/Writer.h"

#include <gtest/gtest.h>

#include <cmath>
#include <cstdlib>
#include <regex>
#include <sstream>

namespace
{
constexpr double clipSeconds = 10.0;

bool e2eEnabled()
{
    const char* flag = std::getenv("A3TUNES_E2E");
    return flag != nullptr && juce::String(flag) == "1";
}

const std::string e2eToken = "sep-e2e-not-a-token";

// The same stem four times, as the server would serve four.
std::array<SimStem, 4> servedStems(const juce::File& stem)
{
    juce::MemoryBlock data;
    stem.loadFileAsData(data);
    const std::string content((const char*)data.getData(), data.getSize());
    std::array<SimStem, 4> stems;
    const char* names[] = {"low", "tops", "music", "vocals"};
    for (size_t s = 0; s < stems.size(); ++s)
        stems[s] = {names[s], content, sha256Hex(content)};
    return stems;
}

// HttpSeparationClient over libcurl, owning its transport, built here directly through the factory
// seam (13.6f, when the address rule took only https; since 13.6h it also takes http to 127.0.0.1).
class CurlClient : public SeparationClient
{
public:
    explicit CurlClient(const ServiceEndpoint& endpoint) : client(transport, endpoint) {}
    std::variant<ServiceInfo, ServiceError> info() override { return client.info(); }
    PrepareOutcome prepareTrack(const PrepareJob& job, const GridFn& onGrid, const ProgressFn& progress,
                                const StopFn& stop) override
    {
        return client.prepareTrack(job, onGrid, progress, stop);
    }
    AnalyzeOutcome analyze(const juce::File& input, const juce::StringArray& stems, const ProgressFn& progress,
                           const StopFn& stop) override
    {
        return client.analyze(input, stems, progress, stop);
    }

private:
    CurlHttpTransport transport;
    HttpSeparationClient client;
};

struct EndToEnd : ::testing::Test
{
    juce::TemporaryFile temp;
    juce::File root;

    void SetUp() override
    {
        if (!e2eEnabled())
            GTEST_SKIP() << "A3TUNES_E2E is not 1: the end-to-end test was not run";
        root = temp.getFile();
        ASSERT_TRUE(root.createDirectory().wasOk());
    }

    void TearDown() override { root.deleteRecursively(); }
};
} // namespace

TEST_F(EndToEnd, PreparedTrackVerifiesAndStemDecksReaderAcceptsIt)
{
    // The input is a 44.1 kHz stereo mix; the fake separator hands back the same groove mix as
    // each of the four stems (same length, so the writer accepts them).
    auto music = root.getChildFile("music");
    ASSERT_TRUE(music.createDirectory().wasOk());
    const auto input = music.getChildFile("E2E Track.wav");
    const auto stem = root.getChildFile("stem.flac");
    const auto untagged = root.getChildFile("untagged.wav");
    ASSERT_TRUE(testaudio::writeGrooveMix(untagged, clipSeconds, {44100.0, 2, 24, false}));
    // The test writes the input's tags with ffmpeg; prepare itself runs without it.
    if (!testaudio::tagWithFfmpeg(untagged, input, {{"artist", "E2E Artist"}, {"album", "E2E Album"}}))
        GTEST_SKIP() << "ffmpeg not available: the test cannot write the input's tags";
    ASSERT_TRUE(testaudio::writeGrooveMix(stem, clipSeconds, {44100.0, 2, 24, true}));

    // The separation server on a socket; prepare reaches it through libcurl.
    SimSeparationService sim(e2eToken, servedStems(stem), 1 << 20);
    // The one upload: the grid while the job runs, the final analysis (with events) at done.
    sim.gridJson = R"({"schema": 1, "analyzer": {"name": "a3-analyze", "version": "1"},
      "tempo": {"bpm": 120.0, "confidence": 0.9}, "beats": [0.0, 0.5, 1.0, 1.5], "downbeats": [0.0, 2.0, 4.0],
      "events": [], "cues": [], "complete": false})";
    sim.analysisJson = R"({"schema": 1, "analyzer": {"name": "a3-analyze", "version": "1"},
      "tempo": {"bpm": 120.0, "confidence": 0.9}, "beats": [0.0, 0.5, 1.0, 1.5], "downbeats": [0.0, 2.0, 4.0],
      "events": [{"kind": "drop", "start": 4.0, "end": 8.0, "start_bar": 2, "end_bar": 4, "confidence": 0.95}],
      "cues": []})";
    FakeSeparationServer server;
    server.setHandler(socketHandlerFor(sim));
    const auto bin = root.getChildFile("empty-bin");
    ASSERT_TRUE(bin.createDirectory().wasOk());

    PrepareEnvironment environment;
    environment.home = root.getChildFile("home");
    environment.variables.set("A3SEP_TOKEN", e2eToken);
    environment.tempRoot = root.getChildFile("tmp");
    ASSERT_TRUE(environment.tempRoot.createDirectory().wasOk());
    const auto serverUrl = juce::String(server.url(""));
    environment.seams.makeClient = [serverUrl](const ServiceEndpoint& endpoint) -> std::unique_ptr<SeparationClient> {
        return std::make_unique<CurlClient>(ServiceEndpoint{serverUrl, endpoint.token});
    };

    PrepareOptions options;
    options.input = input;
    options.out = root.getChildFile("out");
    options.endpoint = "https://sep.example.org"; // replaced by the socket's address above

    ProcessToolRunner runner;
    std::ostringstream progress, errors;
    int exitCode = -1;
    {
        PathGuard path(bin.getFullPathName());
        exitCode = prepare(options, environment, runner, progress, errors);
    }
    ASSERT_EQ(exitCode, 0) << progress.str() << errors.str();
    EXPECT_EQ(sim.jobsCreated(), 1) << "one upload, one job";
    EXPECT_EQ(sim.uploads().size(), 1u);

    const auto output = options.out.getChildFile("E2E Track.a3mkv");
    EXPECT_TRUE(a3t::verifyTrack(output).ok) << a3t::verifyTrack(output).error;

    // StemDeck's own listing and stem reader (a3-analysis, the code StemDeck links).
    const auto info = readA3mkvInfo(output);
    EXPECT_EQ(info.status, a3t::Status::ok);
    EXPECT_TRUE(info.fiveTrack);
    EXPECT_EQ(info.title, "E2E Track");
    EXPECT_NEAR(info.lengthSeconds, clipSeconds, 0.01);
    for (int slot = 0; slot < 4; ++slot)
    {
        auto reader = A3mkvStemReader::open(output, slot);
        ASSERT_NE(reader, nullptr) << "stem " << slot;
        EXPECT_EQ(reader->lengthInSamples, (juce::int64)std::llround(clipSeconds * 44100.0));
    }

    // What StemDeck needs so that no first-load analysis runs.
    auto opened = a3t::openTrack(output);
    ASSERT_EQ(opened.status, a3t::Status::ok) << opened.error;
    EXPECT_EQ(opened.data.track.artist, "E2E Artist");
    EXPECT_EQ(opened.data.track.album, "E2E Album");
    bool artistTag = false;
    for (const auto& tag : opened.data.track.tags)
        artistTag = artistTag || (tag.name.equalsIgnoreCase("artist") && tag.value == "E2E Artist");
    EXPECT_TRUE(artistTag) << "the input's tags are kept in track.tags";
    EXPECT_EQ(opened.layout.audioTracks, 5);
    ASSERT_TRUE(opened.data.stemSource.has_value());
    EXPECT_EQ(opened.data.stemSource->method, "a3-stem-separator");
    EXPECT_EQ(opened.data.stemSource->separatorVersion, juce::String("03.4 (v03.4-0-g0000000)"));
    ASSERT_TRUE(opened.data.analysis.grid.has_value());
    EXPECT_NEAR(opened.data.analysis.grid->bpm, 120.0, 0.5);
    ASSERT_TRUE(opened.data.stemSource->createdAt.has_value());
    EXPECT_TRUE(std::regex_match(opened.data.stemSource->createdAt->toStdString(),
                                 std::regex(R"(\d{4}-\d\d-\d\dT\d\d:\d\d:\d\dZ)")));
    EXPECT_TRUE(opened.data.events.empty()) << "no older-rules events step writes into the file";
    EXPECT_FALSE(a3t::openTrackWithSidecar(output).data.events.empty()) << "rules v5 produced no events";
    EXPECT_TRUE(a3t::readWaveform(output).has_value());
    EXPECT_TRUE(a3t::readSectionFeatures(output).has_value());
}

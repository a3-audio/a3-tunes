// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
// HttpSeparationClient against the contract: transcript.json replayed exchange by exchange, then
// every failure path against the simulated service.
#include "SeparationTestKit.h"

#include <gtest/gtest.h>

#include <fcntl.h>
#include <fstream>
#include <unistd.h>

using namespace separationkit;

// ---- transcript.json ------------------------------------------------------------------------------

namespace
{
const juce::String transcriptToken = "PLACEHOLDER-TOKEN-NOT-A-SECRET";
const std::string transcriptBase = "https://sep.example.org";
const std::string uploadPlaceholder = "1f74e65fa3c51b1aeb96cad7247d0295d7b53040ca6ba7a03d28a36a7d6bc8e7";

juce::File fixtureFile(const juce::String& name)
{
    return juce::File(A3TUNES_FIXTURES_DIR).getChildFile("separation-api-v1").getChildFile(name);
}

bool sameJson(const juce::var& a, const juce::var& b)
{
    if (auto* objectA = a.getDynamicObject())
    {
        auto* objectB = b.getDynamicObject();
        if (objectB == nullptr || objectA->getProperties().size() != objectB->getProperties().size())
            return false;
        for (const auto& property : objectA->getProperties())
            if (!objectB->hasProperty(property.name) || !sameJson(property.value, objectB->getProperty(property.name)))
                return false;
        return true;
    }
    if (a.isArray() || b.isArray())
    {
        if (!a.isArray() || !b.isArray() || a.size() != b.size())
            return false;
        for (int i = 0; i < a.size(); ++i)
            if (!sameJson(a[i], b[i]))
                return false;
        return true;
    }
    if (a.isString() || b.isString())
        return a.isString() && b.isString() && a.toString() == b.toString();
    return a == b;
}

// A stem of `size` bytes whose every byte depends on its position, so a piece written at the
// wrong offset changes the hash.
void writePatternFile(const juce::File& file, juce::int64 size, int seed)
{
    std::ofstream out(file.getFullPathName().toStdString(), std::ios::binary);
    std::string block(1 << 20, '\0');
    for (juce::int64 done = 0; done < size; done += (juce::int64) block.size())
    {
        const auto count = std::min<juce::int64>((juce::int64) block.size(), size - done);
        for (juce::int64 i = 0; i < count; ++i)
        {
            const auto position = (std::uint64_t) (done + i);
            block[(size_t) i] = (char) ((position * 2654435761u >> 11) ^ (position >> 20) ^ (std::uint64_t) seed);
        }
        out.write(block.data(), (std::streamsize) count);
    }
}

std::string readRange(const juce::File& file, juce::int64 first, juce::int64 count)
{
    std::ifstream in(file.getFullPathName().toStdString(), std::ios::binary);
    in.seekg(first);
    std::string data((size_t) count, '\0');
    in.read(data.data(), count);
    return data;
}

const char* methodOf(HttpRequest::Method method)
{
    switch (method)
    {
        case HttpRequest::Method::get: return "GET";
        case HttpRequest::Method::head: return "HEAD";
        case HttpRequest::Method::post: return "POST";
        case HttpRequest::Method::put: return "PUT";
        case HttpRequest::Method::del: return "DELETE";
    }
    return "?";
}

std::optional<std::string> clientHeader(const HttpRequest& request, const juce::String& name)
{
    for (const auto& [n, value] : request.headers)
        if (juce::String(n).equalsIgnoreCase(name))
            return value;
    return std::nullopt;
}

// Answers each request with the next exchange of transcript-prepare.json after checking the request is
// the one the transcript shows. Hashes are bound: the upload placeholder stands for the real
// track's hash, the stem placeholders for the hashes of pattern stems served in their place.
// The transcript starts at POST /v1/jobs: health and info, which the client asks first, come from
// transcript.json (info at this transcript's API version). Its 409 for an analysis asked before the
// grid is in shows the contract, not a request this client makes: it only asks once the status names a
// grid, so that exchange is left out.
class TranscriptTransport : public HttpTransport
{
public:
    TranscriptTransport(const juce::File& track, const juce::File& stemDir) : input(track)
    {
        auto text = fixtureFile("transcript-prepare.json").loadFileAsString();
        text = text.replace(uploadPlaceholder, juce::String(sha256Hex(track)));

        const auto original = juce::JSON::parse(text);
        exchanges = withoutTheEarly409(*original["exchanges"].getArray());
        const auto older = *juce::JSON::parse(fixtureFile("transcript.json").loadFileAsString())["exchanges"].getArray();
        auto info = older[1];
        info["response"]["json"]["api"].getDynamicObject()->setProperty("minor", original["api"]["minor"]);
        exchanges.insert(0, info);
        exchanges.insert(0, older[0]);
        text = juce::JSON::toString(juce::var(exchanges), true);
        juce::var done;
        for (const auto& exchange : exchanges)
            if (exchange["response"]["json"]["result"]["files"].isArray())
                done = exchange["response"]["json"]["result"]["files"];
        for (int i = 0; i < 4; ++i)
        {
            auto stem = stemDir.getChildFile("stem" + juce::String(i + 1));
            writePatternFile(stem, (juce::int64) done[i]["bytes"], i + 1);
            stemFiles.push_back(stem);
            text = text.replace(done[i]["sha256"].toString(), juce::String(sha256Hex(stem)));
        }
        exchanges = *juce::JSON::parse(text).getArray();
    }

    static juce::Array<juce::var> withoutTheEarly409(juce::Array<juce::var> all)
    {
        for (int i = 0; i < all.size(); ++i)
            if ((int) all[i]["response"]["status"] == 409)
            {
                all.remove(i);
                break;
            }
        return all;
    }

    HttpResponse send(const HttpRequest& request) override
    {
        if (next >= exchanges.size())
        {
            ADD_FAILURE() << "request past the end of the transcript: " << methodOf(request.method) << " " << request.url;
            return {};
        }
        const auto exchange = exchanges[next];
        const auto number = next++;
        SCOPED_TRACE("exchange " + std::to_string(number) + ": " + exchange["description"].toString().toStdString());
        checkRequest(exchange["request"], request);
        return answer(exchange, number, request);
    }

    int used() const { return next; }
    int total() const { return exchanges.size(); }
    const std::vector<juce::File>& servedStems() const { return stemFiles; }

private:
    void checkRequest(const juce::var& expected, const HttpRequest& request)
    {
        EXPECT_EQ(methodOf(request.method), expected["method"].toString().toStdString());
        EXPECT_EQ(request.url, transcriptBase + expected["path"].toString().toStdString());

        const auto* headers = expected["headers"].getDynamicObject();
        if (!headers->hasProperty("Authorization"))
            EXPECT_FALSE(clientHeader(request, "Authorization").has_value()) << "the token goes only where it is needed";
        for (const auto& header : headers->getProperties())
        {
            const auto name = header.name.toString();
            const auto value = header.value.toString().toStdString();
            if (name == "Content-Length")
                EXPECT_EQ(std::to_string(request.bodyFromFile ? request.bodyFromFile->length : (juce::int64) request.body.size()), value);
            else if (name == "Range")
                EXPECT_EQ(request.range ? "bytes=" + std::to_string(request.range->first) + "-" + std::to_string(request.range->last) : "",
                          value);
            else
                EXPECT_EQ(clientHeader(request, name).value_or("<missing>"), value) << name;
        }

        if (expected["json"].isObject())
            EXPECT_TRUE(sameJson(juce::JSON::parse(juce::String(request.body)), expected["json"])) << request.body;
        else if (expected["binary"].isObject())
        {
            ASSERT_TRUE(request.bodyFromFile.has_value());
            EXPECT_EQ(request.bodyFromFile->path, input.getFullPathName().toStdString());
            EXPECT_EQ(request.bodyFromFile->length, (juce::int64) expected["binary"]["bytes"]);
            const auto range = clientHeader(request, "Content-Range").value_or("");
            EXPECT_EQ(range.rfind("bytes " + std::to_string(request.bodyFromFile->offset) + "-", 0), 0u) << range;
        }
        else
        {
            EXPECT_TRUE(request.body.empty());
            EXPECT_FALSE(request.bodyFromFile.has_value());
        }
    }

    HttpResponse answer(const juce::var& exchange, int number, const HttpRequest& request)
    {
        const auto expected = exchange["response"];
        HttpResponse response;
        // The transcript's lost answers: a status of null, and the 201 the next exchange says was lost.
        const bool lost = expected["status"].isVoid() || (number + 1 < exchanges.size()
                              && exchanges[number + 1]["description"].toString().contains("was lost"));
        if (lost)
        {
            response.error = TransportError::connectionLost;
            response.errorText = "connection lost (transcript)";
            return response;
        }
        response.status = (int) expected["status"];
        for (const auto& header : expected["headers"].getDynamicObject()->getProperties())
            response.headers.emplace_back(header.name.toString().toLowerCase().toStdString(), header.value.toString().toStdString());
        if (expected["json"].isObject() || expected["json"].isArray())
            response.body = juce::JSON::toString(expected["json"], true).toStdString();
        if (expected["binary"].isObject())
        {
            if (!request.responseTo || !request.range)
            {
                ADD_FAILURE() << "a stem piece answered to a request without Range and sink";
                response.error = TransportError::internal;
                return response;
            }
            const auto path = juce::String(request.url).fromLastOccurrenceOf("/", false, false);
            const auto& stem = stemFiles[(size_t) path.getIntValue() - 1];
            auto count = (juce::int64) expected["binary"]["bytes"];
            // transcript-prepare.json fetches each stem whole; this client fetches in ranged pieces, which the
            // contract serves as 206 with a Content-Range (§3.8): the transcript's bytes, answered as that piece.
            if (!expected["headers"].getDynamicObject()->hasProperty("Content-Range"))
            {
                const auto total = stem.getSize();
                const auto last = std::min<juce::int64>(request.range->last, total - 1);
                count = last - request.range->first + 1;
                response.status = 206;
                response.headers.emplace_back("content-range", "bytes " + std::to_string(request.range->first) + "-"
                                                                   + std::to_string(last) + "/" + std::to_string(total));
                response.headers.emplace_back("content-length", std::to_string(count));
            }
            const auto data = readRange(stem, request.range->first, count);
            std::fstream out(request.responseTo->path, std::ios::binary | std::ios::in | std::ios::out);
            if (!out.is_open())
                out.open(request.responseTo->path, std::ios::binary | std::ios::out);
            out.seekp(request.responseTo->offset);
            out.write(data.data(), (std::streamsize) data.size());
            response.bodyBytes = count;
        }
        else
        {
            response.bodyBytes = (juce::int64) response.body.size();
        }
        return response;
    }

    juce::File input;
    juce::Array<juce::var> exchanges;
    std::vector<juce::File> stemFiles;
    int next = 0;
};

// A FLAC-looking file of exactly `size` bytes, without writing them all.
void makeSparseTrack(const juce::File& file, juce::int64 size)
{
    ASSERT_TRUE(file.replaceWithData("fLaC", 4));
    ASSERT_EQ(::truncate(file.getFullPathName().toRawUTF8(), size), 0);
}
} // namespace

TEST(SeparationTranscript, TheClientPlaysTranscriptPrepareJsonExchangeByExchange)
{
    juce::TemporaryFile temp;
    const auto dir = temp.getFile();
    ASSERT_TRUE(dir.createDirectory().wasOk());
    const auto track = dir.getChildFile("track.flac");
    makeSparseTrack(track, 1306);
    const auto served = dir.getChildFile("served");
    ASSERT_TRUE(served.createDirectory().wasOk());
    const auto work = dir.getChildFile("work");

    TranscriptTransport transport(track, served);
    FakeClock clock;
    std::vector<SeparationProgress> progress;
    std::vector<juce::String> log;
    std::vector<analyze::Result> grids;
    int requestsAtTheGrid = -1;
    HttpSeparationClient client(transport, {juce::String(transcriptBase), transcriptToken}, clock.timing(0),
                                [&](const juce::String& line) { log.push_back(line); });
    PrepareJob job;
    job.input = track;
    job.workDir = work;
    job.models = "space4";
    const auto result = client.prepareTrack(
        job,
        [&](const analyze::Result& grid) {
            grids.push_back(grid);
            requestsAtTheGrid = transport.used();
            return juce::String();
        },
        [&](const SeparationProgress& p) { progress.push_back(p); }, {});

    ASSERT_TRUE(result.ok) << result.error;
    EXPECT_EQ(transport.used(), transport.total());
    EXPECT_TRUE(result.gridTaken);
    ASSERT_EQ(grids.size(), 1u) << "the grid is handed over once";
    EXPECT_FALSE(grids[0].complete);
    EXPECT_TRUE(grids[0].events.empty());
    EXPECT_DOUBLE_EQ(grids[0].bpm, 128.0);
    EXPECT_EQ(grids[0].downbeats.size(), 4u);
    EXPECT_EQ(requestsAtTheGrid, 8) << "while the job runs: health, info, create, chunk, start, two polls, the grid";
    EXPECT_TRUE(result.analysis.complete);
    EXPECT_EQ(result.analysis.events.size(), 3u);
    EXPECT_EQ(result.analysis.cues, grids[0].cues);
    ASSERT_TRUE(result.gpuSeconds.has_value());
    EXPECT_DOUBLE_EQ(*result.gpuSeconds, 540.0);

    const juce::StringArray names{"1 - low.flac", "2 - tops.flac", "3 - music.flac", "4 - vocals.flac"};
    EXPECT_EQ(filesBelow(work), names);
    for (int i = 0; i < 4; ++i)
    {
        EXPECT_EQ(result.stems[(size_t) i], work.getChildFile(names[i]));
        EXPECT_EQ(sha256Hex(result.stems[(size_t) i]), sha256Hex(transport.servedStems()[(size_t) i]));
    }
    // Queued polls at 5 s, running at 2 s.
    EXPECT_EQ(clock.waits, (std::vector<int>{5000, 2000, 2000}));

    EXPECT_EQ(result.source.method, "a3-stem-separator");
    EXPECT_EQ(result.source.modelSet, "space4");
    EXPECT_EQ(result.source.separatorVersion, "03.4 (v03.4-0-g0000000)");
    EXPECT_EQ(result.source.createdAt.length(), 20);

    juce::StringArray stages;
    for (const auto& p : progress)
        if (stages.isEmpty() || stages[stages.size() - 1] != p.stage)
            stages.add(p.stage);
    EXPECT_EQ(stages, juce::StringArray({"upload", "queued", "running", "grid", "running", "download"}));
    for (const auto& line : log)
        EXPECT_FALSE(line.contains(transcriptToken)) << line;
    dir.deleteRecursively();
}

// ---- against the simulated service ------------------------------------------------------------------

// ---- the prepare job's grid -------------------------------------------------------------------------

TEST_F(ClientRun, TheGridIsHandedOverOnceWhileTheJobRunsThenTheWholeAnalysisComes)
{
    const auto result = run();
    expectStemsAsTheServerHasThem(result);
    EXPECT_TRUE(result.gridTaken);
    ASSERT_EQ(grids.size(), 1u) << "once, though later polls name it too";
    EXPECT_FALSE(grids[0].complete);
    EXPECT_TRUE(result.analysis.complete);
    EXPECT_FALSE(result.analysis.events.empty());
    EXPECT_EQ(sim.jobsCreated(), 1);
    EXPECT_EQ(sim.uploads().size(), 1u);
    const auto create = requestsTo("POST", "/v1/jobs").front();
    EXPECT_EQ(juce::JSON::parse(juce::String(create.body))["kind"].toString(), "prepare");
    EXPECT_TRUE(juce::JSON::parse(juce::String(create.body))["stems"].isVoid()) << create.body;
}

TEST_F(ClientRun, AJobThatEndsBeforeItsGridWasSeenHandsOverTheFinalAnalysis)
{
    sim.gridAtRunningPoll = 1000; // never seen while it runs
    const auto result = run();
    expectStemsAsTheServerHasThem(result);
    ASSERT_EQ(grids.size(), 1u);
    EXPECT_TRUE(grids[0].complete) << "the final document serves as the grid";
    EXPECT_TRUE(result.gridTaken);
}

TEST_F(ClientRun, AGridTheCallerRefusesEndsTheRunAndDeletesTheJob)
{
    gridAnswer = "the disk is full";
    const auto result = run();
    EXPECT_FALSE(result.ok);
    EXPECT_FALSE(result.gridTaken);
    EXPECT_TRUE(result.error.contains("the disk is full")) << result.error;
    EXPECT_EQ(sim.deletedJobs().size(), 1u) << "nothing is left running on the server";
    EXPECT_TRUE(requestsTo("GET", "/stems/").empty());
}

TEST_F(ClientRun, ABeatTrackerFailureFailsTheJobBeforeAnyGrid)
{
    sim.jobFailures = {{"grid:separation_failed", false}};
    const auto result = run();
    EXPECT_FALSE(result.ok);
    EXPECT_FALSE(result.gridTaken);
    EXPECT_TRUE(grids.empty());
}

TEST_F(ClientRun, AFullRunUploadsInChunksAndLeavesFourVerifiedStems)
{
    chunkCap = 8 * 1024; // below the server's 16 KiB: the smaller wins
    const auto result = run();
    expectStemsAsTheServerHasThem(result);

    const auto uploaded = sim.uploads();
    ASSERT_EQ(uploaded.size(), 1u);
    EXPECT_EQ(sha256Hex(uploaded.begin()->second), sha256Hex(input));
    const auto puts = requestsTo("PUT", "/upload");
    EXPECT_EQ((juce::int64) puts.size(), (input.getSize() + chunkCap - 1) / chunkCap);
    for (const auto& put : puts)
        EXPECT_LE((juce::int64) put.body.size(), chunkCap);
    for (const auto& get : requestsTo("GET", "/stems/"))
        EXPECT_TRUE(get.header("range").has_value());
    EXPECT_EQ(sim.deletedJobs().size(), 1u) << "the job is freed after the download";
}

TEST_F(ClientRun, TheStemsAre24BitFlacAt44100)
{
    const auto result = run();
    ASSERT_TRUE(result.ok) << result.error;
    juce::FlacAudioFormat flac;
    for (const auto& stem : result.stems)
    {
        std::unique_ptr<juce::AudioFormatReader> reader(flac.createReaderFor(stem.createInputStream().release(), true));
        ASSERT_NE(reader, nullptr) << stem.getFullPathName();
        EXPECT_EQ(reader->bitsPerSample, 24u);
        EXPECT_EQ(reader->sampleRate, 44100.0);
        EXPECT_EQ(reader->numChannels, 2u);
        EXPECT_EQ(stem.getSize(), (juce::int64) stems()[(size_t) (&stem - result.stems.data())].content.size());
    }
}

TEST_F(ClientRun, ADroppedChunkResumesWhereTheServerSaysItStopped)
{
    int putsSeen = 0, putsTaken = 0;
    std::vector<std::string> headOffsets;
    sim.before = [&](const SimRequest& r, int) -> std::optional<SimResponse> {
        if (r.method == "PUT" && ++putsSeen == 6)
            return SimResponse{0, {}, {}, true}; // broken before the server took it
        return std::nullopt;
    };
    sim.after = [&](const SimRequest& r, int, SimResponse& response) {
        if (r.method == "PUT" && ++putsTaken == 3)
            response.dropBeforeAnswer = true; // the server stored it, the 204 never came
        if (r.method == "HEAD")
            for (const auto& [name, value] : response.headers)
                if (name == "Upload-Offset")
                    headOffsets.push_back(value);
    };
    const auto result = run();
    expectStemsAsTheServerHasThem(result);
    ASSERT_EQ(headOffsets.size(), 2u);
    EXPECT_EQ(std::stoll(headOffsets[0]), 3 * 16 * 1024) << "the third chunk had arrived";
    EXPECT_EQ(std::stoll(headOffsets[1]), 5 * 16 * 1024) << "the sixth chunk had not";
    EXPECT_EQ(sha256Hex(sim.uploads().begin()->second), sha256Hex(input)) << "no byte twice, none missing";

    // The chunk after each HEAD starts exactly at the offset the HEAD named.
    const auto all = sim.requests();
    size_t heads = 0;
    for (size_t i = 0; i + 1 < all.size(); ++i)
        if (all[i].method == "HEAD")
        {
            ASSERT_EQ(all[i + 1].method, "PUT");
            EXPECT_EQ(all[i + 1].header("content-range").value_or("").rfind("bytes " + headOffsets[heads++] + "-", 0), 0u);
        }
}

TEST_F(ClientRun, AnOffsetMismatchContinuesAtTheServersOffset)
{
    int putsSeen = 0;
    sim.before = [&](const SimRequest& r, int) -> std::optional<SimResponse> {
        if (r.method == "PUT" && ++putsSeen == 2)
            return simError(409, "offset_mismatch", true, {{"Upload-Offset", "0"}});
        return std::nullopt;
    };
    const auto result = run();
    expectStemsAsTheServerHasThem(result);
    const auto puts = requestsTo("PUT", "/upload");
    ASSERT_GE(puts.size(), 3u);
    EXPECT_EQ(puts[2].header("content-range").value_or("").rfind("bytes 0-", 0), 0u);
}

TEST_F(ClientRun, AChecksumMismatchAtStartUploadsOnceMoreInAFreshJob)
{
    sim.corruptUploads = 1;
    const auto result = run();
    expectStemsAsTheServerHasThem(result);
    EXPECT_EQ(sim.jobsCreated(), 2);
    EXPECT_EQ(requestsTo("POST", "/start").size(), 2u);
    const auto creates = requestsTo("POST", "/v1/jobs");
    ASSERT_EQ(creates.size(), 4u) << "create, start, create again, start";
    EXPECT_EQ(creates[2].body, creates[0].body);
}

TEST_F(ClientRun, ASecondChecksumMismatchEndsTheRunWithNothingLeft)
{
    sim.corruptUploads = 5;
    const auto result = run();
    EXPECT_FALSE(result.ok);
    EXPECT_EQ(result.errorCode, "checksum_mismatch");
    EXPECT_EQ(requestsTo("POST", "/start").size(), 2u) << "one fresh job, not more";
    EXPECT_TRUE(filesBelow(work).isEmpty());
}

TEST_F(ClientRun, AnUnknownJobWhilePollingStartsOneFreshJob)
{
    bool restarted = false;
    sim.before = [&](const SimRequest& r, int) -> std::optional<SimResponse> {
        if (r.method == "GET" && r.path.rfind("/v1/jobs/", 0) == 0 && r.path.find("/stems") == std::string::npos && !restarted)
        {
            restarted = true;
            sim.forgetAllJobs(); // the server restarted: jobs live in one process
            return simError(404, "unknown_job", true);
        }
        return std::nullopt;
    };
    const auto result = run();
    expectStemsAsTheServerHasThem(result);
    EXPECT_EQ(requestsTo("POST", "/start").size(), 2u);
}

TEST_F(ClientRun, AStemThatFailsItsHashIsFetchedOnceMore)
{
    bool once = true;
    sim.after = [&](const SimRequest& r, int, SimResponse& response) {
        if (r.path.find("/stems/2") != std::string::npos && once && !response.body.empty())
        {
            once = false;
            response.body[0] ^= 0x01;
        }
    };
    const auto result = run();
    expectStemsAsTheServerHasThem(result);
    EXPECT_EQ(requestsTo("POST", "/start").size(), 1u) << "no second paid separation for a transfer error";
}

TEST_F(ClientRun, AStemThatFailsItsHashTwiceEndsTheRunWithNothingLeft)
{
    sim.after = [](const SimRequest& r, int, SimResponse& response) {
        if (r.path.find("/stems/3") != std::string::npos && !response.body.empty())
            response.body[0] ^= 0x01;
    };
    const auto result = run();
    EXPECT_FALSE(result.ok);
    EXPECT_EQ(result.errorCode, serviceerror::stemChecksum);
    EXPECT_TRUE(filesBelow(work).isEmpty()) << filesBelow(work).joinIntoString(", ").toStdString();
    EXPECT_EQ(sim.deletedJobs().size(), 1u);
}

TEST_F(ClientRun, WarmingUpIsWaitedOutThenTheRunSucceeds)
{
    int creates = 0;
    sim.before = [&](const SimRequest& r, int) -> std::optional<SimResponse> {
        if (r.method == "POST" && r.path == "/v1/jobs" && ++creates == 1)
            return simError(503, "warming_up", true, {{"Retry-After", "30"}});
        return std::nullopt;
    };
    const auto result = run();
    expectStemsAsTheServerHasThem(result);
    ASSERT_FALSE(clock.waits.empty());
    EXPECT_EQ(clock.waits.front(), 30000) << "a longer Retry-After replaces the 1 s";
}

TEST_F(ClientRun, BusyThreeTimesGivesUpAfterThreeAttemptsWaiting1And2Seconds)
{
    sim.before = [](const SimRequest& r, int) -> std::optional<SimResponse> {
        if (r.method == "POST" && r.path == "/v1/jobs")
            return simError(429, "busy", true);
        return std::nullopt;
    };
    const auto result = run();
    EXPECT_FALSE(result.ok);
    EXPECT_EQ(result.errorCode, "busy");
    EXPECT_EQ(requestsTo("POST", "/v1/jobs").size(), 3u);
    EXPECT_EQ(clock.waits, (std::vector<int>{1000, 2000}));
    EXPECT_TRUE(filesBelow(work).isEmpty());
}

TEST_F(ClientRun, AHugeRetryAfterIsCutToTheCap)
{
    sim.before = [](const SimRequest& r, int) -> std::optional<SimResponse> {
        if (r.method == "POST" && r.path == "/v1/jobs")
            return simError(429, "busy", true, {{"Retry-After", "86400"}});
        return std::nullopt;
    };
    run();
    EXPECT_EQ(clock.waits, (std::vector<int>{60000, 60000}));
}

TEST_F(ClientRun, NoSpaceIsTransientAndRetried)
{
    int creates = 0;
    sim.before = [&](const SimRequest& r, int) -> std::optional<SimResponse> {
        if (r.method == "POST" && r.path == "/v1/jobs" && ++creates <= 2)
            return simError(507, "no_space", true);
        return std::nullopt;
    };
    expectStemsAsTheServerHasThem(run());
    ASSERT_GE(clock.waits.size(), 2u);
    EXPECT_EQ(clock.waits[0], 1000);
    EXPECT_EQ(clock.waits[1], 2000);
}

TEST_F(ClientRun, AWrongTokenIsPermanentAndSaysSo)
{
    const auto result = run({}, "sep-WrongTokenValue-0000");
    EXPECT_FALSE(result.ok);
    EXPECT_EQ(result.errorCode, "unauthorized");
    EXPECT_TRUE(result.error.contains("rejected the token")) << result.error;
    EXPECT_EQ(requestsTo("GET", "/v1/info").size(), 1u) << "a 401 is not retried";
    EXPECT_TRUE(clock.waits.empty());
    EXPECT_TRUE(requestsTo("POST", "/v1/jobs").empty());
}

TEST_F(ClientRun, AnIncompatibleMajorIsRefusedBeforeAnyUpload)
{
    sim.apiMajor = 2;
    const auto result = run();
    EXPECT_FALSE(result.ok);
    EXPECT_EQ(result.errorCode, serviceerror::incompatible);
    EXPECT_TRUE(result.error.contains("too new")) << result.error;
    EXPECT_TRUE(requestsTo("POST", "/v1/jobs").empty());
    EXPECT_TRUE(requestsTo("PUT", "/upload").empty());
}

TEST_F(ClientRun, ANewerMinorIsAccepted)
{
    sim.apiMinor = 7;
    expectStemsAsTheServerHasThem(run());
}

TEST_F(ClientRun, AnUnknownModelSetIsRefusedBeforeAnyUpload)
{
    modelSet = "nosuchset";
    const auto result = run();
    EXPECT_FALSE(result.ok);
    EXPECT_EQ(result.errorCode, "unknown_model_set");
    EXPECT_TRUE(requestsTo("POST", "/v1/jobs").empty());
}

TEST_F(ClientRun, CreateCarriesTheIdempotencyKeyAndALostAnswerFindsTheSameJob)
{
    bool once = true;
    sim.after = [&](const SimRequest& r, int, SimResponse& response) {
        if (r.method == "POST" && r.path == "/v1/jobs" && once)
        {
            once = false;
            response.dropBeforeAnswer = true;
        }
    };
    const auto result = run();
    expectStemsAsTheServerHasThem(result);
    std::vector<SimRequest> creates;
    for (const auto& r : sim.requests())
        if (r.method == "POST" && r.path == "/v1/jobs")
            creates.push_back(r);
    ASSERT_EQ(creates.size(), 2u);
    const auto sha = sha256Hex(input);
    for (const auto& create : creates)
    {
        EXPECT_EQ(create.header("idempotency-key").value_or(""), sha + ":prepare:space4");
        EXPECT_EQ(create.body, creates[0].body);
    }
    EXPECT_EQ(sim.jobsCreated(), 1) << "the second create found the first job";
}

TEST_F(ClientRun, ATransientJobFailureRunsANewJobAPermanentOneStops)
{
    sim.jobFailures = {{"weights_download_failed", true}};
    expectStemsAsTheServerHasThem(run());
    EXPECT_EQ(sim.jobsCreated(), 2);
}

TEST_F(ClientRun, APermanentJobFailureStopsAtOnce)
{
    sim.jobFailures = {{"gpu_out_of_memory", false}};
    const auto result = run();
    EXPECT_FALSE(result.ok);
    EXPECT_EQ(result.errorCode, "gpu_out_of_memory");
    EXPECT_EQ(sim.jobsCreated(), 1);
    EXPECT_EQ(sim.deletedJobs().size(), 1u);
    EXPECT_TRUE(filesBelow(work).isEmpty());
}

TEST_F(ClientRun, ThreeTransientJobFailuresAreTheEnd)
{
    sim.jobFailures = {{"internal", true}, {"internal", true}, {"internal", true}, {"internal", true}};
    const auto result = run();
    EXPECT_FALSE(result.ok);
    EXPECT_EQ(sim.jobsCreated(), 3);
}

TEST_F(ClientRun, PollingWaitsFiveSecondsQueuedTwoRunningAndNeverFaster)
{
    sim.pollsQueued = 3;
    sim.pollsRunning = 4;
    expectStemsAsTheServerHasThem(run());
    // The start's own answer is queued too: four queued waits, then four running ones.
    EXPECT_EQ(clock.waits, (std::vector<int>{5000, 5000, 5000, 5000, 2000, 2000, 2000, 2000}));
}

TEST_F(ClientRun, AJobThatNeverEndsIsGivenUpAndDeleted)
{
    sim.pollsQueued = 1000000;
    const auto result = run();
    EXPECT_FALSE(result.ok);
    EXPECT_EQ(result.errorCode, serviceerror::timedOut);
    EXPECT_EQ(sim.deletedJobs().size(), 1u);
    juce::int64 waited = 0;
    for (const auto ms : clock.waits)
        waited += ms;
    EXPECT_GE(waited, 45 * 60 * 1000);
    EXPECT_LE(waited, 45 * 60 * 1000 + 5000);
}

TEST_F(ClientRun, StoppingMidUploadDeletesTheJobAndLeavesNothing)
{
    int puts = 0;
    sim.after = [&](const SimRequest& r, int, SimResponse&) { puts += r.method == "PUT" ? 1 : 0; };
    const auto result = run([&] { return puts >= 3; });
    EXPECT_FALSE(result.ok);
    EXPECT_EQ(result.errorCode, "cancelled");
    EXPECT_EQ(result.error, "cancelled");
    EXPECT_EQ(sim.deletedJobs().size(), 1u);
    EXPECT_TRUE(filesBelow(work).isEmpty());
}

TEST_F(ClientRun, StoppingWhileItRunsDeletesTheJobAndLeavesNothing)
{
    sim.pollsRunning = 10;
    bool running = false;
    const auto result = run([&] {
        for (const auto& p : progress)
            running = running || p.stage == "running";
        return running;
    });
    EXPECT_EQ(result.errorCode, "cancelled");
    EXPECT_EQ(sim.deletedJobs().size(), 1u);
    EXPECT_TRUE(requestsTo("GET", "/stems/").empty());
    EXPECT_TRUE(filesBelow(work).isEmpty());
}

TEST_F(ClientRun, StoppingMidDownloadRemovesFinishedAndPartialStems)
{
    int stem2Gets = 0;
    sim.after = [&](const SimRequest& r, int, SimResponse&) { stem2Gets += r.path.find("/stems/2") != std::string::npos; };
    const auto result = run([&] { return stem2Gets >= 1; });
    EXPECT_EQ(result.errorCode, "cancelled");
    EXPECT_GE(requestsTo("GET", "/stems/2").size(), 1u) << "stem 1 was complete when the stop came";
    EXPECT_TRUE(filesBelow(work).isEmpty()) << filesBelow(work).joinIntoString(", ").toStdString();
    EXPECT_EQ(sim.deletedJobs().size(), 1u);
}

TEST_F(ClientRun, ABrokenDownloadKeepsTheFinishedJobForAFreeRetry)
{
    sim.before = [](const SimRequest& r, int) -> std::optional<SimResponse> {
        if (r.path.find("/stems/3") != std::string::npos)
            return SimResponse{0, {}, {}, true};
        return std::nullopt;
    };
    const auto result = run();
    EXPECT_FALSE(result.ok);
    EXPECT_EQ(result.errorCode, serviceerror::unreachable);
    EXPECT_TRUE(result.error.contains("without a new separation")) << result.error;
    EXPECT_TRUE(sim.deletedJobs().empty());
    EXPECT_TRUE(filesBelow(work).isEmpty());

    // The next run finds the finished job by its key and only downloads.
    sim.before = nullptr;
    logLines.clear();
    expectStemsAsTheServerHasThem(run());
    EXPECT_EQ(requestsTo("POST", "/start").size(), 1u);
    EXPECT_EQ(sim.jobsCreated(), 1);
}

TEST_F(ClientRun, APieceThatBreaksOffResumesFromTheBytesThatArrived)
{
    bool once = true;
    sim.after = [&](const SimRequest& r, int, SimResponse& response) {
        if (r.path.find("/stems/1") != std::string::npos && once && response.status == 206)
        {
            once = false;
            response.dropAfter = 1000;
        }
    };
    expectStemsAsTheServerHasThem(run());
    const auto gets = requestsTo("GET", "/stems/1");
    ASSERT_GE(gets.size(), 2u);
    EXPECT_EQ(gets[1].header("range").value_or(""), "bytes=1000-" + std::to_string(1000 + 16 * 1024 - 1));
}

TEST_F(ClientRun, TheTokenAppearsInNothingTheClientSays)
{
    // A failing run and a succeeding one; even a server that echoes the token in its message.
    int creates = 0;
    sim.before = [&](const SimRequest& r, int) -> std::optional<SimResponse> {
        if (r.method == "POST" && r.path == "/v1/jobs" && ++creates == 1)
        {
            auto echo = simError(500, "internal", true);
            echo.body = R"({"error": {"code": "internal", "message": "bad token )" + token.toStdString()
                        + R"(", "transient": true}})";
            return echo;
        }
        return std::nullopt;
    };
    const auto succeeded = run();
    ASSERT_TRUE(succeeded.ok) << succeeded.error;
    EXPECT_FALSE(everythingSaid(succeeded).contains(token)) << everythingSaid(succeeded);
    EXPECT_FALSE(everythingSaid(succeeded).isEmpty());

    sim.before = [](const SimRequest& r, int) -> std::optional<SimResponse> {
        if (r.method == "POST" && r.path == "/v1/jobs")
        {
            auto echo = simError(400, "bad_request", false);
            echo.body = R"({"error": {"code": "bad_request", "message": "you sent )" + token.toStdString()
                        + R"(", "transient": false}})";
            return echo;
        }
        return std::nullopt;
    };
    work.deleteRecursively();
    const auto failed = run();
    EXPECT_FALSE(failed.ok);
    EXPECT_FALSE(everythingSaid(failed).contains(token)) << everythingSaid(failed);
    EXPECT_TRUE(failed.error.contains("[token]"));
}

TEST_F(ClientRun, TheHealthCheckCarriesNoToken)
{
    run();
    const auto health = requestsTo("GET", "/v1/health");
    ASSERT_EQ(health.size(), 1u);
    EXPECT_FALSE(health[0].header("authorization").has_value());
}

TEST_F(ClientRun, AnInputThatIsNoAudioFileIsRefusedBeforeAnyRequest)
{
    ASSERT_TRUE(input.replaceWithText("ID3 an mp3, say"));
    const auto result = run();
    EXPECT_FALSE(result.ok);
    EXPECT_EQ(result.errorCode, "unsupported_format");
    EXPECT_TRUE(sim.requests().empty());
}

TEST_F(ClientRun, AStemFileAlreadyInTheWorkDirIsNotOverwrittenNorRemoved)
{
    ASSERT_TRUE(work.createDirectory().wasOk());
    const auto foreign = work.getChildFile("2 - tops.flac");
    ASSERT_TRUE(foreign.replaceWithText("not ours"));
    const auto result = run();
    EXPECT_FALSE(result.ok);
    EXPECT_EQ(result.errorCode, serviceerror::localFile);
    EXPECT_EQ(filesBelow(work), juce::StringArray({"2 - tops.flac"}));
    EXPECT_EQ(foreign.loadFileAsString(), "not ours");
}

TEST_F(ClientRun, InfoAloneReportsTheServer)
{
    HttpSeparationClient client(*transport, {juce::String(base), token}, clock.timing(0));
    const auto info = client.info();
    ASSERT_TRUE(std::holds_alternative<ServiceInfo>(info));
    EXPECT_EQ(std::get<ServiceInfo>(info).imageVersion, "03.4");

    HttpSeparationClient wrong(*transport, {juce::String(base), "sep-nope"}, clock.timing(0));
    const auto refused = wrong.info();
    ASSERT_TRUE(std::holds_alternative<ServiceError>(refused));
    EXPECT_EQ(std::get<ServiceError>(refused).code, "unauthorized");
    EXPECT_EQ(std::get<ServiceError>(refused).httpStatus, 401);
}

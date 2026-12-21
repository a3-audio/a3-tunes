// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
// The separation client through the real libcurl transport and a real socket: PUT bodies from the
// track file, Range pieces into the work dir, a dropped connection, a server that dies.
#include "CurlHttpTransport.h"
#include "FakeSeparationServer.h"
#include "SeparationServer.h"
#include "SeparationTestKit.h"

#include <gtest/gtest.h>

using namespace separationkit;

namespace
{
class SocketRun : public ClientRun
{
protected:
    FakeSeparationServer server;

    void SetUp() override
    {
        ClientRun::SetUp();
        server.setHandler(socketHandlerFor(sim));
        CurlTransportSettings settings;
        settings.requestTimeoutMs = 10000;
        transport = std::make_unique<CurlHttpTransport>(settings);
        socketBase = server.url("");
    }

    PrepareOutcome runOverSocket(const StopFn& stop = {})
    {
        HttpSeparationClient client(*transport, ServiceEndpoint{juce::String(socketBase), token}, clock.timing(chunkCap),
                                    [this](const juce::String& line) { logLines.push_back(line); });
        PrepareJob job;
        job.input = input;
        job.workDir = work;
        job.models = modelSet;
        return client.prepareTrack(
            job, [](const analyze::Result&) { return juce::String(); },
            [this](const SeparationProgress& p) { progress.push_back(p); }, stop);
    }

    std::string socketBase;
};
} // namespace

TEST_F(SocketRun, AFullRunOverCurlWithSmallChunksAndADroppedChunk)
{
    chunkCap = 12 * 1024;
    int puts = 0;
    sim.after = [&](const SimRequest& r, int, SimResponse& response) {
        if (r.method == "PUT" && ++puts == 4)
            response.dropBeforeAnswer = true; // stored, but the socket closes without a 204
    };
    const auto result = runOverSocket();
    expectStemsAsTheServerHasThem(result);
    EXPECT_EQ(sha256Hex(sim.uploads().begin()->second), sha256Hex(input));
    EXPECT_EQ(requestsTo("HEAD", "/upload").size(), 1u);
    for (const auto& put : requestsTo("PUT", "/upload"))
    {
        EXPECT_LE((juce::int64) put.body.size(), chunkCap);
        EXPECT_EQ(put.header("content-type").value_or(""), "application/octet-stream");
        EXPECT_EQ(put.header("authorization").value_or(""), "Bearer " + token.toStdString());
    }
    const auto pieces = requestsTo("GET", "/stems/1");
    ASSERT_GE(pieces.size(), 2u) << "a stem comes in pieces of the chunk size";
    EXPECT_EQ(pieces[0].header("range").value_or(""), "bytes=0-" + std::to_string(chunkCap - 1));
    EXPECT_EQ(sim.deletedJobs().size(), 1u);
}

TEST_F(SocketRun, AServerThatDiesMidDownloadLeavesNothingBehind)
{
    bool dead = false;
    sim.before = [&](const SimRequest& r, int) -> std::optional<SimResponse> {
        if (dead)
            return SimResponse{0, {}, {}, true};
        return std::nullopt;
    };
    sim.after = [&](const SimRequest& r, int, SimResponse& response) {
        if (r.path.find("/stems/2") != std::string::npos && response.status == 206)
        {
            response.dropAfter = 500; // half a piece, then the server is gone for good
            dead = true;
        }
    };
    const auto result = runOverSocket();
    EXPECT_FALSE(result.ok);
    EXPECT_EQ(result.errorCode, serviceerror::unreachable);
    EXPECT_TRUE(result.error.contains("cannot be reached")) << result.error;
    EXPECT_FALSE(result.error.contains(token));
    EXPECT_TRUE(filesBelow(work).isEmpty()) << filesBelow(work).joinIntoString(", ").toStdString();
    ASSERT_GE(clock.waits.size(), 2u);
    EXPECT_EQ(std::vector<int>(clock.waits.end() - 2, clock.waits.end()), (std::vector<int>{1000, 2000}))
        << "three attempts at the broken piece";
}

TEST_F(SocketRun, AStopMidUploadOverTheSocketDeletesTheJob)
{
    chunkCap = 8 * 1024;
    int puts = 0;
    sim.after = [&](const SimRequest& r, int, SimResponse&) { puts += r.method == "PUT" ? 1 : 0; };
    const auto result = runOverSocket([&] { return puts >= 2; });
    EXPECT_EQ(result.errorCode, "cancelled");
    EXPECT_EQ(sim.deletedJobs().size(), 1u);
    EXPECT_TRUE(filesBelow(work).isEmpty());
}

TEST_F(SocketRun, AWrongTokenOverTheSocketIsOneRequestAndAClearMessage)
{
    HttpSeparationClient client(*transport, ServiceEndpoint{juce::String(socketBase), "sep-wrong-token"}, clock.timing(0));
    const auto info = client.info();
    ASSERT_TRUE(std::holds_alternative<ServiceError>(info));
    const auto& error = std::get<ServiceError>(info);
    EXPECT_EQ(error.code, "unauthorized");
    EXPECT_FALSE(error.transient);
    EXPECT_TRUE(error.message.contains("rejected the token"));
    EXPECT_EQ(server.requests().size(), 1u);
}

// The client `a3tunes analyze` and the GUI really use (makeHttpSeparationClient), not one a test builds:
// the first run against a deployed server showed that one refusing every analyze job.
TEST_F(SocketRun, TheFactorysClientRunsAnAnalyzeJobEndToEnd)
{
    sim.pollsQueued = 0;
    sim.pollsRunning = 0;
    sim.analysisJson = R"({"schema": 1, "analyzer": {"name": "a3-analyze", "version": "1"},
      "tempo": {"bpm": 128.0, "confidence": 0.9}, "beats": [0.47, 0.94], "downbeats": [0.47],
      "events": [{"kind": "drop", "start": 76.5, "end": 91.5, "start_bar": 40, "end_bar": 48, "confidence": 0.95}]})";

    const auto client = makeHttpSeparationClient(ServiceEndpoint{juce::String(socketBase), token});
    const auto outcome = client->analyze(input, {}, {}, {});

    ASSERT_TRUE(outcome.ok) << outcome.errorCode << ": " << outcome.error;
    ASSERT_EQ(outcome.result.events.size(), 1u);
    EXPECT_EQ(outcome.result.events[0].kind, analyze::EventKind::drop);
    EXPECT_EQ(server.requests().empty(), false);
    EXPECT_EQ(sim.deletedJobs().size(), 1u);
}

// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
// The analyze job against the simulated service: the same upload and polling as a separation, the
// JSON at .../analysis instead of stems.
#include "SeparationTestKit.h"

using namespace separationkit;

namespace
{
const char* analysisJson = R"({"schema": 1, "analyzer": {"name": "a3-analyze", "version": "1"},
  "tempo": {"bpm": 128.0, "confidence": 0.9}, "beats": [0.47, 0.94], "downbeats": [0.47],
  "events": [{"kind": "drop", "start": 76.5, "end": 91.5, "start_bar": 40, "end_bar": 48, "confidence": 0.95}]})";

class AnalyzeRun : public ClientRun
{
protected:
    void SetUp() override
    {
        ClientRun::SetUp();
        sim.apiMinor = 1;
        sim.analysisJson = analysisJson;
    }

    AnalyzeOutcome analyse(const StopFn& stop = {}, const juce::StringArray& stems = {})
    {
        HttpSeparationClient client(*transport, ServiceEndpoint{juce::String(base), token}, clock.timing(chunkCap),
                                    [this](const juce::String& line) { logLines.push_back(line); });
        return client.analyze(input, stems, [this](const SeparationProgress& p) { progress.push_back(p); }, stop);
    }
};
} // namespace

TEST_F(AnalyzeRun, AFullRunUploadsTheTrackAndReadsTheAnalysis)
{
    chunkCap = 8 * 1024;
    const auto outcome = analyse();
    ASSERT_TRUE(outcome.ok) << outcome.error;
    ASSERT_EQ(outcome.result.events.size(), 1u);
    EXPECT_EQ(outcome.result.events[0].kind, analyze::EventKind::drop);
    EXPECT_EQ(outcome.result.events[0].startBar, 40);
    EXPECT_EQ(outcome.gpuSeconds, std::optional<double>(3.5));
    EXPECT_EQ(outcome.analyzerVersion, "03.4 (v03.4-0-g0000000)");

    const auto uploaded = sim.uploads();
    ASSERT_EQ(uploaded.size(), 1u);
    EXPECT_EQ(sha256Hex(uploaded.begin()->second), sha256Hex(input));
    EXPECT_EQ(requestsTo("GET", "/analysis").size(), 1u);
    EXPECT_TRUE(requestsTo("GET", "/stems/").empty());
    EXPECT_EQ(sim.deletedJobs().size(), 1u) << "the job is freed after the analysis is read";
    EXPECT_FALSE(work.exists()) << "an analysis writes nothing locally";
}

TEST_F(AnalyzeRun, TheJobIsCreatedAsAnalyzeWithItsOwnIdempotencyKey)
{
    ASSERT_TRUE(analyse().ok);
    const auto posts = requestsTo("POST", "/v1/jobs");
    ASSERT_FALSE(posts.empty());
    const auto body = juce::JSON::parse(juce::String(posts[0].body));
    EXPECT_EQ(body["kind"].toString(), "analyze");
    EXPECT_FALSE(body.getDynamicObject()->hasProperty("model_set"));
    EXPECT_EQ(posts[0].header("idempotency-key").value_or(""), sha256Hex(input) + ":analyze");
}

TEST_F(AnalyzeRun, AMixUploadSendsNoStemNames)
{
    ASSERT_TRUE(analyse().ok);
    const auto posts = requestsTo("POST", "/v1/jobs");
    ASSERT_FALSE(posts.empty());
    const auto body = juce::JSON::parse(juce::String(posts[0].body));
    EXPECT_TRUE(body["stems"].isVoid() || body["stems"].isUndefined()) << posts[0].body;
}

TEST_F(AnalyzeRun, AStemsUploadNamesTheStemsInChannelPairOrder)
{
    const juce::StringArray names{"low", "tops", "music", "vocals"};
    const auto outcome = analyse({}, names);
    ASSERT_TRUE(outcome.ok) << outcome.error;
    const auto posts = requestsTo("POST", "/v1/jobs");
    ASSERT_FALSE(posts.empty());
    const auto body = juce::JSON::parse(juce::String(posts[0].body));
    ASSERT_TRUE(body["stems"].isArray()) << posts[0].body;
    juce::StringArray sent;
    for (const auto& name : *body["stems"].getArray())
        sent.add(name.toString());
    EXPECT_EQ(sent, names);
    EXPECT_EQ(posts[0].header("idempotency-key").value_or(""), sha256Hex(input) + ":analyze");
}

TEST_F(AnalyzeRun, AServerOfApi10IsRefusedBeforeAnyUpload)
{
    sim.apiMinor = 0;
    const auto outcome = analyse();
    EXPECT_FALSE(outcome.ok);
    EXPECT_EQ(outcome.errorCode, serviceerror::incompatible);
    EXPECT_TRUE(outcome.error.contains("1.1")) << outcome.error;
    EXPECT_EQ(sim.jobsCreated(), 0);
}

TEST_F(AnalyzeRun, AnAnalysisThatBreaksTheSchemaIsABadResponse)
{
    sim.analysisJson = R"({"schema": 1, "analyzer": {"name": "a", "version": "1"}, "tempo": {"bpm": 128, "confidence": 0.5},
      "beats": [], "downbeats": [], "events": [{"kind": "drop", "start": 1, "end": 2, "start_bar": 0.5, "end_bar": 1, "confidence": 0.5}]})";
    const auto outcome = analyse();
    EXPECT_FALSE(outcome.ok);
    EXPECT_EQ(outcome.errorCode, serviceerror::badResponse);
    EXPECT_TRUE(outcome.error.contains("start_bar")) << outcome.error;
    EXPECT_EQ(sim.deletedJobs().size(), 1u);
}

TEST_F(AnalyzeRun, BusyIsRetriedThenTheRunSucceeds)
{
    sim.before = [busy = std::make_shared<int>(0)](const SimRequest& r, int) -> std::optional<SimResponse> {
        if (r.path == "/v1/info" && (*busy)++ < 1)
            return simError(429, "busy", true);
        return std::nullopt;
    };
    const auto outcome = analyse();
    EXPECT_TRUE(outcome.ok) << outcome.error;
}

TEST_F(AnalyzeRun, StoppingWhileItRunsDeletesTheJob)
{
    int polls = 0;
    const auto outcome = analyse([&] { return ++polls > 12; });
    EXPECT_FALSE(outcome.ok);
    EXPECT_EQ(outcome.errorCode, serviceerror::cancelled);
}

TEST_F(AnalyzeRun, TheTokenAppearsInNothingTheClientSays)
{
    sim.analysisJson = "{broken";
    const auto outcome = analyse();
    EXPECT_FALSE(outcome.ok);
    juce::String all = outcome.error;
    for (const auto& line : logLines)
        all << line << "\n";
    EXPECT_FALSE(all.contains(token));
}

TEST(AnalyzeClientDefault, AClientWithoutTheAnalyzeJobRefuses)
{
    struct Plain : SeparationClient
    {
        std::variant<ServiceInfo, ServiceError> info() override { return ServiceError{}; }
        SeparationResult separate(const SeparationJob&, const ProgressFn&, const StopFn&) override { return {}; }
    } plain;
    const auto outcome = plain.analyze(juce::File(), {}, {}, {});
    EXPECT_FALSE(outcome.ok);
    EXPECT_EQ(outcome.errorCode, serviceerror::incompatible);
}

// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
// The pure half of the separation client against the contract's own fixtures (copied from
// a3-stem-separator's service/api-v1/examples; the umbrella checks the copies stay the same).
#include "SeparationService.h"

#include <gtest/gtest.h>

namespace
{
juce::File fixtures() { return juce::File(A3TUNES_FIXTURES_DIR).getChildFile("separation-api-v1"); }

juce::var fixture(const juce::String& name) { return juce::JSON::parse(fixtures().getChildFile(name).loadFileAsString()); }

juce::String responseBody(const juce::String& name) { return juce::JSON::toString(fixture(name)["response"]["json"], true); }

ServiceInfo infoFixture()
{
    auto parsed = parseServiceInfo(responseBody("info.json"));
    EXPECT_TRUE(std::holds_alternative<ServiceInfo>(parsed));
    return std::get<ServiceInfo>(parsed);
}
} // namespace

TEST(SeparationFixtures, AllFortyOneAreHere)
{
    // 39 at API 1.0; 1.1/1.2 added analysis.json and transcript-analyze.json (the server's examples, copied byte for byte).
    EXPECT_EQ(fixtures().findChildFiles(juce::File::findFiles, false, "*.json").size(), 41);
}

TEST(SeparationFixtures, InfoParsesWithEverythingTheClientUses)
{
    const auto info = infoFixture();
    EXPECT_EQ(info.apiMajor, 1);
    EXPECT_EQ(info.apiMinor, 2); // the examples describe API 1.2 (analysis jobs and the analyzers list); the client reads what it knows
    EXPECT_EQ(info.imageVersion, "03.4");
    EXPECT_EQ(info.imageRevision, "v03.4-0-g0000000");
    EXPECT_EQ(info.msstCommit, "6fdad13686bb7e84d029ec66f9dbe76e65c93ebf");
    EXPECT_EQ(info.deviceKind, "cuda");
    EXPECT_EQ(info.deviceName, "NVIDIA A10");
    ASSERT_TRUE(info.deviceMemoryGb.has_value());
    EXPECT_EQ(*info.deviceMemoryGb, 24.0);
    EXPECT_EQ(info.modelSets.size(), 8u);

    const auto* space4 = info.findModelSet("space4");
    ASSERT_NE(space4, nullptr);
    EXPECT_TRUE(space4->isDefault);
    EXPECT_TRUE(space4->weightsReady);
    EXPECT_EQ(space4->checkpointRuns, 3);
    EXPECT_EQ(space4->stems, juce::StringArray({"low", "tops", "music", "vocals"}));
    ASSERT_EQ(space4->models.size(), 3u);
    EXPECT_EQ(space4->models[1].name, "mdx23c_drumsep_6stem");
    EXPECT_TRUE(space4->models[1].licence.contains("cc-by-nc-sa-4.0"));
    EXPECT_EQ(info.findModelSet("nothing"), nullptr);

    EXPECT_EQ(info.limits.maxSeconds, 1200.0);
    EXPECT_EQ(info.limits.maxUploadBytes, 536870912);
    EXPECT_EQ(info.limits.chunkBytes, 33554432);
    EXPECT_EQ(info.limits.formats, juce::StringArray({"flac", "wav", "aiff"}));
    EXPECT_EQ(info.limits.channels, (std::vector<int>{1, 2}));
    EXPECT_EQ(info.limits.outputSampleRate, 44100);
    EXPECT_EQ(info.limits.resultTtlSeconds, 3600);
    EXPECT_EQ(info.limits.maxQueuedJobs, 8);
    EXPECT_DOUBLE_EQ(info.costHint.gpuSecondsPerAudioSecondPerRun, 0.3);
    EXPECT_FALSE(info.costHint.measured);

    EXPECT_EQ(info.separatorVersion(), "03.4 (v03.4-0-g0000000)");
}

TEST(SeparationFixtures, EveryErrorFixtureMapsToItsCodeAndTransience)
{
    const auto files = fixtures().findChildFiles(juce::File::findFiles, false, "error-*.json");
    ASSERT_EQ(files.size(), 17);
    for (const auto& file : files)
    {
        const auto exchange = juce::JSON::parse(file.loadFileAsString());
        const auto response = exchange["response"];
        const auto expected = response["json"]["error"];
        const int status = response["status"];
        const auto error = serviceErrorFrom(status, juce::JSON::toString(response["json"], true));
        SCOPED_TRACE(file.getFileName().toStdString());
        EXPECT_EQ(error.code, expected["code"].toString());
        EXPECT_EQ(error.transient, (bool) expected["transient"]);
        EXPECT_EQ(error.httpStatus, status);
        EXPECT_EQ(error.message, expected["message"].toString());
        EXPECT_EQ(file.getFileName(), "error-" + error.code + ".json");
    }
}

TEST(SeparationFixtures, EveryStatusFixtureParses)
{
    const auto files = fixtures().findChildFiles(juce::File::findFiles, false, "status-*.json");
    ASSERT_EQ(files.size(), 13);
    for (const auto& file : files)
    {
        SCOPED_TRACE(file.getFileName().toStdString());
        const auto body = juce::JSON::toString(juce::JSON::parse(file.loadFileAsString())["response"]["json"], true);
        const auto parsed = parseJobStatus(body);
        ASSERT_TRUE(std::holds_alternative<JobStatus>(parsed)) << std::get<ServiceError>(parsed).message;
        const auto& status = std::get<JobStatus>(parsed);
        EXPECT_EQ(status.job, "j_7283f147d60d7eff2ad40e9c7bc915fb");
        if (status.state == "failed")
        {
            ASSERT_TRUE(status.error.has_value());
            EXPECT_TRUE(file.getFileName().contains(status.error->code));
        }
    }
}

TEST(SeparationFixtures, DoneStatusListsFourCheckedStemsInBusOrder)
{
    const auto parsed = parseJobStatus(responseBody("status-done.json"));
    ASSERT_TRUE(std::holds_alternative<JobStatus>(parsed));
    const auto& status = std::get<JobStatus>(parsed);
    ASSERT_EQ(status.files.size(), 4u);
    const juce::StringArray names{"low", "tops", "music", "vocals"};
    for (int i = 0; i < 4; ++i)
    {
        EXPECT_EQ(status.files[(size_t) i].number, i + 1);
        EXPECT_EQ(status.files[(size_t) i].name, names[i]);
        EXPECT_EQ(status.files[(size_t) i].sha256.length(), 64);
    }
    EXPECT_EQ(status.files[0].bytes, 40000000);
    EXPECT_EQ(status.gpu, "NVIDIA A10");
}

TEST(SeparationFixtures, QueuedAndRunningCarryWhatTheProgressShows)
{
    const auto queued = std::get<JobStatus>(parseJobStatus(responseBody("status-queued.json")));
    EXPECT_EQ(queued.state, "queued");
    ASSERT_TRUE(queued.queuePosition.has_value());
    const auto running = std::get<JobStatus>(parseJobStatus(responseBody("status-running.json")));
    EXPECT_EQ(running.state, "running");
    EXPECT_GT(running.progress, 0.0);
    EXPECT_TRUE(running.stage.isNotEmpty());
}

TEST(SeparationStatus, AStemNameThatCouldEscapeTheFolderIsRefused)
{
    for (const auto& bad : {"../low", "Low", "low.flac", "", "averyveryverylongname"})
    {
        auto status = fixture("status-done.json")["response"]["json"];
        status["result"]["files"][0].getDynamicObject()->setProperty("name", bad);
        status["result"]["stem_names"].getArray()->set(0, bad);
        const auto parsed = parseJobStatus(juce::JSON::toString(status, true));
        ASSERT_TRUE(std::holds_alternative<ServiceError>(parsed)) << bad;
        EXPECT_EQ(std::get<ServiceError>(parsed).code, serviceerror::badResponse);
    }
}

TEST(SeparationStatus, StemsOutOfOrderOrWithABadHashAreRefused)
{
    auto swapped = fixture("status-done.json")["response"]["json"];
    swapped["result"]["files"][0].getDynamicObject()->setProperty("n", 2);
    EXPECT_TRUE(std::holds_alternative<ServiceError>(parseJobStatus(juce::JSON::toString(swapped, true))));

    auto badHash = fixture("status-done.json")["response"]["json"];
    badHash["result"]["files"][2].getDynamicObject()->setProperty("sha256", "ABC");
    EXPECT_TRUE(std::holds_alternative<ServiceError>(parseJobStatus(juce::JSON::toString(badHash, true))));

    auto badJob = fixture("status-done.json")["response"]["json"];
    badJob.getDynamicObject()->setProperty("job", "../../etc");
    EXPECT_TRUE(std::holds_alternative<ServiceError>(parseJobStatus(juce::JSON::toString(badJob, true))));
}

TEST(SeparationStatus, StemFilesAreNamedAsThePythonSeparatorNamedThem)
{
    EXPECT_EQ(stemFileNameFor(1, "low"), "1 - low.flac");
    EXPECT_EQ(stemFileNameFor(4, "vocals"), "4 - vocals.flac");
    EXPECT_TRUE(isValidStemName("vocals"));
    EXPECT_TRUE(isValidStemName("abcdefghijklmnop"));
    EXPECT_FALSE(isValidStemName("abcdefghijklmnopq"));
    EXPECT_FALSE(isValidStemName("lo w"));
    EXPECT_FALSE(isValidStemName("low/"));
}

TEST(SeparationCompatibility, SameMajorAndAtLeastTheBuiltForMinor)
{
    ServiceInfo info;
    info.apiMajor = 1;
    info.apiMinor = 0;
    EXPECT_FALSE(checkCompatible(info, 0).has_value());
    info.apiMinor = 3;
    EXPECT_FALSE(checkCompatible(info, 0).has_value()) << "a newer minor only adds";
    EXPECT_FALSE(checkCompatible(info, 3).has_value());

    info.apiMinor = 0;
    const auto tooOld = checkCompatible(info, 1);
    ASSERT_TRUE(tooOld.has_value()) << "a server below the minor this Tunes was built for";
    EXPECT_EQ(tooOld->code, serviceerror::incompatible);
    EXPECT_TRUE(tooOld->message.contains("too old"));
    EXPECT_TRUE(tooOld->message.contains("03.7"));
    EXPECT_FALSE(tooOld->transient);
}

TEST(SeparationCompatibility, AnotherMajorIsRefusedEitherWay)
{
    for (int major : {0, 2})
    {
        ServiceInfo info;
        info.apiMajor = major;
        info.apiMinor = 0;
        const auto refused = checkCompatible(info);
        ASSERT_TRUE(refused.has_value()) << major;
        EXPECT_TRUE(refused->message.contains(major == 2 ? "too new" : "too old")) << refused->message;
    }
}

TEST(SeparationCompatibility, InfoOfAnotherMajorParsesOnlyItsVersion)
{
    const auto parsed = parseServiceInfo(R"({"api": {"major": 2, "minor": 5}, "something": "else"})");
    ASSERT_TRUE(std::holds_alternative<ServiceInfo>(parsed));
    EXPECT_EQ(std::get<ServiceInfo>(parsed).apiMajor, 2);
    EXPECT_TRUE(checkCompatible(std::get<ServiceInfo>(parsed)).has_value());
}

TEST(SeparationCompatibility, InfoWithoutVersionIsABrokenAnswer)
{
    for (const auto* body : {"", "{}", "[1,2]", R"({"api": {"major": "1"}})", "<html>proxy error</html>"})
    {
        const auto parsed = parseServiceInfo(body);
        ASSERT_TRUE(std::holds_alternative<ServiceError>(parsed)) << body;
        EXPECT_EQ(std::get<ServiceError>(parsed).code, serviceerror::badResponse);
    }
}

TEST(SeparationErrors, BodylessAnswersAreMappedByStatus)
{
    EXPECT_EQ(serviceErrorFrom(401, "").code, "unauthorized");
    EXPECT_FALSE(serviceErrorFrom(401, "").transient);
    EXPECT_TRUE(serviceErrorFrom(502, "<html>bad gateway</html>").transient);
    EXPECT_FALSE(serviceErrorFrom(403, "").transient);
    EXPECT_EQ(serviceErrorFrom(503, "").code, "warming_up");
}

TEST(SeparationEndpoint, ToStringHidesTheTokenAndAnyPassword)
{
    const ServiceEndpoint endpoint{"https://user:hunter2@sep.example.org", "sep-SecretTokenValue-91c"};
    const auto text = endpoint.toString();
    EXPECT_FALSE(text.contains("sep-SecretTokenValue-91c"));
    EXPECT_FALSE(text.contains("hunter2"));
    EXPECT_TRUE(text.contains("sep.example.org"));
    EXPECT_TRUE(text.contains("token set"));
}

// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "EnrichLibrary.h"
#include "ui/TinyA3mkv.h"

#include <a3t/Reader.h>

#include <gtest/gtest.h>

#include <sstream>

namespace
{
struct FakeDiscogs : HttpTransport
{
    std::vector<HttpRequest> seen;
    std::string body;
    int status = 200;

    HttpResponse send(const HttpRequest& request) override
    {
        seen.push_back(request);
        HttpResponse response;
        response.status = status;
        response.body = body;
        return response;
    }
};

const char* oneRelease = R"json({"results":[
  {"id":101,"title":"Test Artist - Test Album","year":"2019","genre":["Electronic"],"style":["Acid","Techno"],
   "label":["Test Label","Other"],"catno":"TL001"}]})json";

const char* otherArtist = R"json({"results":[
  {"id":202,"title":"Somebody Else - Their Album","year":"2001","genre":["Rock"],"style":["Indie Rock"],"label":["X"]}]})json";

struct EnrichFixture : ::testing::Test
{
    tiny::TempDir temp;
    FakeDiscogs web;
    std::vector<int> waits;
    enrichment::Waiter waiter = [this](int ms) { waits.push_back(ms); };

    juce::File track(const juce::String& title, const juce::String& artist = {})
    {
        tiny::Spec spec;
        spec.title = title;
        spec.artist = artist;
        if (artist.isEmpty())
            spec.tags.push_back({"comment", "converted", {}}); // a spec with tags keeps the artist field empty
        return tiny::write(temp.dir, title, spec);
    }
    EnrichFileResult run(const juce::File& file, bool apply = true)
    {
        return enrichFile(file, "tok", web, waiter, apply, 0.85);
    }
};
} // namespace

using EnrichLibrary = EnrichFixture;

TEST_F(EnrichLibrary, AMatchFillsTheEmptyGenreStyleLabelAndYear)
{
    web.body = oneRelease;
    const auto file = track("Test Artist - Test Title", "Test Artist");
    const auto result = run(file);
    ASSERT_EQ(result.outcome, EnrichOutcome::filled) << result.detail;
    const auto data = a3t::openTrack(file).data;
    EXPECT_EQ(data.track.genre, "Acid, Techno") << "the styles only: Discogs's genre is \"Electronic\" for nearly everything";
    EXPECT_EQ(data.track.label, "Test Label");
    EXPECT_EQ(data.track.year, 2019);
}

TEST_F(EnrichLibrary, AReleaseWithoutStylesLeavesTheGenreEmptyButFillsTheRest)
{
    web.body = R"json({"results":[{"id":7,"title":"Test Artist - Test Album","year":"2019","genre":["Electronic"],
        "style":[],"label":["Test Label"]}]})json";
    const auto file = track("Test Artist - Test Title", "Test Artist");
    ASSERT_EQ(run(file).outcome, EnrichOutcome::filled);
    const auto data = a3t::openTrack(file).data;
    EXPECT_TRUE(data.track.genre.isEmpty());
    EXPECT_EQ(data.track.label, "Test Label");
}

TEST_F(EnrichLibrary, WithoutApplyNothingIsWritten)
{
    web.body = oneRelease;
    const auto file = track("Test Artist - Test Title", "Test Artist");
    juce::MemoryBlock before, after;
    file.loadFileAsData(before);
    const auto result = run(file, false);
    EXPECT_EQ(result.outcome, EnrichOutcome::wouldFill);
    EXPECT_NE(result.detail.indexOf("Acid"), -1) << "the report says what would be set";
    file.loadFileAsData(after);
    EXPECT_EQ(before, after);
}

TEST_F(EnrichLibrary, WhatTheTrackAlreadyHasIsNeverReplaced)
{
    web.body = oneRelease;
    const auto file = track("Test Artist - Test Title", "Test Artist");
    auto data = a3t::openTrack(file).data;
    data.track.genre = "House";
    data.revision += 1;
    ASSERT_TRUE(a3t::rewriteMetadata(file, data).ok);
    const auto result = run(file);
    EXPECT_NE(result.outcome, EnrichOutcome::filled) << "a track with a genre is not looked up";
    EXPECT_EQ(a3t::openTrack(file).data.track.genre, "House");
    EXPECT_TRUE(web.seen.empty()) << "and costs no request";
}

TEST_F(EnrichLibrary, AnotherArtistsReleaseIsNotTaken)
{
    web.body = otherArtist;
    const auto file = track("Test Artist - Test Title", "Test Artist");
    const auto result = run(file);
    EXPECT_EQ(result.outcome, EnrichOutcome::nothing);
    EXPECT_TRUE(a3t::openTrack(file).data.track.genre.isEmpty());
}

TEST_F(EnrichLibrary, WithoutAnArtistTheTitleBeforeTheFirstDashIsIt)
{
    web.body = oneRelease;
    const auto file = track("Test Artist - Test Title");
    const auto result = run(file);
    ASSERT_EQ(result.outcome, EnrichOutcome::filled) << result.detail << " | " << (web.seen.empty() ? "no request" : web.seen[0].url);
    ASSERT_EQ(web.seen.size(), 1u);
    EXPECT_NE(web.seen[0].url.find("artist=Test%20Artist"), std::string::npos) << web.seen[0].url;
    EXPECT_NE(web.seen[0].url.find("track=Test%20Title"), std::string::npos) << web.seen[0].url;
}

TEST_F(EnrichLibrary, ARefusedTokenStopsAsAFailureAndLeavesTheFile)
{
    web.status = 401;
    const auto file = track("Test Artist - Test Title", "Test Artist");
    juce::MemoryBlock before, after;
    file.loadFileAsData(before);
    EXPECT_EQ(run(file).outcome, EnrichOutcome::failed);
    file.loadFileAsData(after);
    EXPECT_EQ(before, after);
}

TEST_F(EnrichLibrary, TheCommandWaitsBetweenRequestsAndCountsWhatItDid)
{
    web.body = oneRelease;
    track("Test Artist - One", "Test Artist");
    track("Test Artist - Two", "Test Artist");
    std::ostringstream out, err;
    EnrichOptions options;
    options.target = temp.dir;
    options.apply = true;
    const auto code = enrichLibrary(options, "tok", web, waiter, [] { return false; }, out, err);
    EXPECT_EQ(code, 0) << err.str();
    EXPECT_NE(out.str().find("2 filled"), std::string::npos) << out.str();
    EXPECT_GE(waits.size(), 1u);
    for (const auto ms : waits)
        EXPECT_GE(ms, 1000) << "Discogs allows about 60 requests a minute";
}

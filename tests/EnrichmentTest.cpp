// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
// The lookups of a track's genre and more in MusicBrainz and Discogs, against a transport that answers from a table.
// The fixtures are written by hand in the shape of the services' JSON (invented artists and titles).
#include "Enrichment.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <map>

namespace
{
using namespace enrichment;

struct FakeWeb : HttpTransport
{
    // A request whose URL contains the key gets the response; the first key that matches wins.
    std::vector<std::pair<std::string, HttpResponse>> answers;
    std::vector<HttpRequest> seen;

    HttpResponse send(const HttpRequest& request) override
    {
        seen.push_back(request);
        for (const auto& [key, response] : answers)
            if (request.url.find(key) != std::string::npos)
                return response;
        HttpResponse none;
        none.status = 404;
        return none;
    }

    void answer(const std::string& key, int status, const std::string& body)
    {
        HttpResponse r;
        r.status = status;
        r.body = body;
        answers.push_back({key, r});
    }
};

const char* searchJson = R"json({"created":"x","count":2,"offset":0,"recordings":[
  {"id":"11111111-1111-1111-1111-111111111111","score":100,"title":"Test Title",
   "artist-credit":[{"name":"Test Artist","artist":{"name":"Test Artist"}}]},
  {"id":"22222222-2222-2222-2222-222222222222","score":71,"title":"Test Title (Live)",
   "artist-credit":[{"name":"Test Artist","artist":{"name":"Test Artist"}}]}]})json";

const char* recordingJson = R"json({"id":"11111111-1111-1111-1111-111111111111","title":"Test Title","first-release-date":"2019-05-03",
  "genres":[{"name":"disco","count":1},{"name":"house","count":4}],"isrcs":["QZABC1900001"],
  "releases":[{"title":"Test Album","date":"2019-05-03","status":"Official"}]})json";

const char* discogsJson = R"json({"results":[
  {"title":"Test Artist - Test Album","year":"2019","genre":["Electronic"],"style":["Techno","Minimal"],
   "label":["Test Label","Test Label Records"],"catno":"TL001","type":"release","id":1},
  {"title":"Other Artist - Other Album","year":"2005","genre":["Rock"],"style":["Indie Rock"],"label":["Other"],"catno":"O1","type":"release","id":2}]})json";

TrackIdentity track()
{
    TrackIdentity t;
    t.artist = "Test Artist";
    t.title = "Test Title";
    return t;
}

struct Clock
{
    std::vector<int> waits;
    Waiter waiter() { return [this](int ms) { waits.push_back(ms); }; }
};
} // namespace

TEST(Enrichment, MusicBrainzSearchesThenLooksTheBestRecordingUp)
{
    FakeWeb web;
    web.answer("/ws/2/recording?", 200, searchJson);
    web.answer("/ws/2/recording/11111111-1111-1111-1111-111111111111", 200, recordingJson);
    Clock clock;
    const auto result = lookupMusicBrainz(track(), web, clock.waiter());
    ASSERT_TRUE(result.error.empty()) << result.error;
    ASSERT_EQ(result.candidates.size(), 1u);
    const auto& c = result.candidates[0];
    EXPECT_EQ(c.source, "MusicBrainz");
    EXPECT_NEAR(c.score, 1.0, 1e-9);
    EXPECT_EQ(c.fields.genres, (std::vector<std::string>{"house", "disco"})) << "the most voted first";
    EXPECT_EQ(c.fields.album, "Test Album");
    EXPECT_EQ(c.fields.year, 2019);
    EXPECT_EQ(c.fields.isrc, "QZABC1900001");
    EXPECT_NE(web.seen[0].url.find("fmt=json"), std::string::npos);
    EXPECT_NE(web.seen[0].url.find("Test%20Artist"), std::string::npos) << "the query is URL-encoded: " << web.seen[0].url;
}

TEST(Enrichment, MusicBrainzWaitsASecondBetweenItsRequests)
{
    FakeWeb web;
    web.answer("/ws/2/recording?", 200, searchJson);
    web.answer("/ws/2/recording/1111", 200, recordingJson);
    Clock clock;
    lookupMusicBrainz(track(), web, clock.waiter());
    ASSERT_EQ(web.seen.size(), 2u);
    ASSERT_FALSE(clock.waits.empty());
    EXPECT_GE(clock.waits.front(), 1000);
}

TEST(Enrichment, AnIsrcIsLookedUpBeforeAnySearch)
{
    FakeWeb web;
    web.answer("/ws/2/isrc/QZABC1900001", 200, R"json({"isrc":"QZABC1900001","recordings":[{"id":"11111111-1111-1111-1111-111111111111","title":"Test Title"}]})json");
    web.answer("/ws/2/recording/1111", 200, recordingJson);
    auto identity = track();
    identity.isrc = "QZABC1900001";
    Clock clock;
    const auto result = lookupMusicBrainz(identity, web, clock.waiter());
    ASSERT_EQ(result.candidates.size(), 1u);
    EXPECT_EQ(web.seen.size(), 2u) << "isrc, then the recording: no search";
    EXPECT_NEAR(result.candidates[0].score, 1.0, 1e-9) << "an ISRC is a sure match";
}

TEST(Enrichment, EveryRequestNamesTheClientWithoutAnyContact)
{
    FakeWeb web;
    web.answer("/ws/2/recording?", 200, searchJson);
    web.answer("/ws/2/recording/1111", 200, recordingJson);
    Clock clock;
    lookupMusicBrainz(track(), web, clock.waiter());
    for (const auto& request : web.seen)
    {
        const auto agent = std::find_if(request.headers.begin(), request.headers.end(),
                                        [](const auto& h) { return h.first == "User-Agent"; });
        ASSERT_NE(agent, request.headers.end());
        EXPECT_NE(agent->second.find("A3Tunes"), std::string::npos);
        EXPECT_EQ(agent->second.find('@'), std::string::npos) << "no address in it";
    }
}

TEST(Enrichment, ABusyMusicBrainzIsSaidNotHidden)
{
    FakeWeb web;
    web.answer("/ws/2/", 503, R"json({"error":"The MusicBrainz web server is currently busy. Please try again later."})json");
    Clock clock;
    const auto result = lookupMusicBrainz(track(), web, clock.waiter());
    EXPECT_TRUE(result.candidates.empty());
    EXPECT_NE(result.error.find("busy"), std::string::npos) << result.error;
}

TEST(Enrichment, NothingFoundIsNoCandidateAndNoError)
{
    FakeWeb web;
    web.answer("/ws/2/recording?", 200, R"json({"count":0,"offset":0,"recordings":[]})json");
    Clock clock;
    const auto result = lookupMusicBrainz(track(), web, clock.waiter());
    EXPECT_TRUE(result.error.empty());
    EXPECT_TRUE(result.candidates.empty());
}

TEST(Enrichment, DiscogsGivesGenreStyleLabelAndCatalogNumber)
{
    FakeWeb web;
    web.answer("/database/search", 200, discogsJson);
    const auto result = lookupDiscogs(track(), "tok-123", web);
    ASSERT_TRUE(result.error.empty()) << result.error;
    ASSERT_FALSE(result.candidates.empty());
    const auto& c = result.candidates[0];
    EXPECT_EQ(c.source, "Discogs");
    EXPECT_EQ(c.fields.genres, (std::vector<std::string>{"Electronic"}));
    EXPECT_EQ(c.fields.styles, (std::vector<std::string>{"Techno", "Minimal"}));
    EXPECT_EQ(c.fields.label, "Test Label");
    EXPECT_EQ(c.fields.catalogNumber, "TL001");
    EXPECT_EQ(c.fields.album, "Test Album");
    EXPECT_EQ(c.fields.year, 2019);
    const auto& first = web.seen[0];
    const auto auth = std::find_if(first.headers.begin(), first.headers.end(), [](const auto& h) { return h.first == "Authorization"; });
    ASSERT_NE(auth, first.headers.end());
    EXPECT_EQ(auth->second, "Discogs token=tok-123");
}

TEST(Enrichment, DiscogsRanksTheMatchingArtistFirst)
{
    FakeWeb web;
    web.answer("/database/search", 200, discogsJson);
    const auto result = lookupDiscogs(track(), "tok", web);
    ASSERT_EQ(result.candidates.size(), 2u);
    EXPECT_GT(result.candidates[0].score, result.candidates[1].score);
    EXPECT_EQ(result.candidates[0].fields.album, "Test Album");
}

TEST(Enrichment, DiscogsWithoutATokenAsksNothing)
{
    FakeWeb web;
    const auto result = lookupDiscogs(track(), "", web);
    EXPECT_TRUE(web.seen.empty());
    EXPECT_NE(result.error.find("token"), std::string::npos) << result.error;
}

TEST(Enrichment, ARefusedDiscogsTokenIsNamedAndTheTokenIsNotShown)
{
    FakeWeb web;
    web.answer("/database/search", 401, R"json({"message":"You must authenticate to access this resource."})json");
    const auto result = lookupDiscogs(track(), "tok-secret-999", web);
    EXPECT_NE(result.error.find("token"), std::string::npos) << result.error;
    EXPECT_EQ(result.error.find("tok-secret-999"), std::string::npos) << "the secret never reaches a message";
}

TEST(Enrichment, ATrackWithoutArtistAndTitleIsNotLookedUp)
{
    FakeWeb web;
    Clock clock;
    EXPECT_FALSE(lookupMusicBrainz({}, web, clock.waiter()).error.empty());
    EXPECT_FALSE(lookupDiscogs({}, "tok", web).error.empty());
    EXPECT_TRUE(web.seen.empty());
}

// What to take over: only what the track has not got, one change per field.
TEST(Enrichment, OnlyEmptyFieldsAreOffered)
{
    Fields found;
    found.genres = {"house", "disco"};
    found.styles = {"Deep House"};
    found.label = "Test Label";
    found.album = "Test Album";
    found.year = 2019;

    CurrentFields have;
    have.album = "Kept Album";
    have.year = 2001;
    const auto changes = offeredChanges(have, found);
    const auto has = [&changes](const std::string& field) {
        return std::any_of(changes.begin(), changes.end(), [&](const Change& c) { return c.field == field; });
    };
    EXPECT_TRUE(has("genre"));
    EXPECT_TRUE(has("label"));
    EXPECT_FALSE(has("album")) << "it has one";
    EXPECT_FALSE(has("year")) << "it has one";
    const auto genre = std::find_if(changes.begin(), changes.end(), [](const Change& c) { return c.field == "genre"; });
    EXPECT_EQ(genre->value, "house, disco, Deep House") << "genres then styles, each once, are the genre text";
}

// Both services in one call, best match first.
TEST(Enrichment, LookupAllMergesBothServicesBestFirst)
{
    FakeWeb web;
    web.answer("/ws/2/recording?", 200, searchJson);
    web.answer("/ws/2/recording/1111", 200, recordingJson);
    web.answer("/database/search", 200, discogsJson);
    Clock clock;
    const auto result = lookupAll(track(), "tok", web, clock.waiter());
    EXPECT_TRUE(result.error.empty()) << result.error;
    ASSERT_EQ(result.candidates.size(), 3u);
    EXPECT_NEAR(result.candidates[0].score, 1.0, 1e-9);
    EXPECT_EQ(result.candidates[0].source, "MusicBrainz");
    for (size_t i = 1; i < result.candidates.size(); ++i)
        EXPECT_GE(result.candidates[i - 1].score, result.candidates[i].score);
}

TEST(Enrichment, WithoutATokenOnlyMusicBrainzAsksAndTheHintStaysShort)
{
    FakeWeb web;
    web.answer("/ws/2/recording?", 200, searchJson);
    web.answer("/ws/2/recording/1111", 200, recordingJson);
    Clock clock;
    const auto result = lookupAll(track(), "", web, clock.waiter());
    ASSERT_EQ(result.candidates.size(), 1u);
    EXPECT_EQ(result.candidates[0].source, "MusicBrainz");
    EXPECT_NE(result.error.find("Discogs"), std::string::npos) << "the missing token is said: " << result.error;
    for (const auto& request : web.seen)
        EXPECT_EQ(request.url.find("discogs"), std::string::npos) << "no Discogs request without a token";
}

TEST(Enrichment, OneServiceFailingDoesNotHideTheOther)
{
    FakeWeb web;
    web.answer("/ws/2/", 503, R"json({"error":"busy"})json");
    web.answer("/database/search", 200, discogsJson);
    Clock clock;
    const auto result = lookupAll(track(), "tok", web, clock.waiter());
    EXPECT_FALSE(result.candidates.empty());
    EXPECT_EQ(result.candidates[0].source, "Discogs");
    EXPECT_NE(result.error.find("MusicBrainz"), std::string::npos) << result.error;
}

// The Settings window's Test key: one request to Discogs' identity endpoint, with the token as a header only.
TEST(Enrichment, ADiscogsTokenCheckAsksTheIdentityOnce)
{
    FakeWeb web;
    web.answer("/oauth/identity", 200, R"json({"id":1,"username":"someone"})json");
    const auto check = checkDiscogsToken("tok-check-1", web);
    EXPECT_EQ(check.outcome, TokenCheck::Outcome::works) << check.reason;
    ASSERT_EQ(web.seen.size(), 1u);
    EXPECT_EQ(web.seen[0].url, "https://api.discogs.com/oauth/identity");
    EXPECT_EQ(web.seen[0].url.find("tok-check-1"), std::string::npos) << "never in the URL";
    const auto auth = std::find_if(web.seen[0].headers.begin(), web.seen[0].headers.end(),
                                   [](const auto& h) { return h.first == "Authorization"; });
    ASSERT_NE(auth, web.seen[0].headers.end());
    EXPECT_EQ(auth->second, "Discogs token=tok-check-1");
}

TEST(Enrichment, ARefusedDiscogsTokenCheckSaysWhyWithoutTheToken)
{
    FakeWeb web;
    web.answer("/oauth/identity", 401, R"json({"message":"Invalid consumer token."})json");
    const auto check = checkDiscogsToken("tok-secret-998", web);
    EXPECT_EQ(check.outcome, TokenCheck::Outcome::refused);
    EXPECT_NE(check.reason.find("401"), std::string::npos) << check.reason;
    EXPECT_EQ(check.reason.find("tok-secret-998"), std::string::npos);
}

TEST(Enrichment, AnUnreachableDiscogsIsNotARefusedToken)
{
    FakeWeb web;
    HttpResponse down;
    down.error = TransportError::connectFailed;
    down.errorText = "could not connect";
    web.answers.push_back({"/oauth/identity", down});
    const auto check = checkDiscogsToken("tok", web);
    EXPECT_EQ(check.outcome, TokenCheck::Outcome::notReached);
    EXPECT_NE(check.reason.find("could not connect"), std::string::npos) << check.reason;

    FakeWeb none;
    EXPECT_EQ(checkDiscogsToken("", none).outcome, TokenCheck::Outcome::refused);
    EXPECT_TRUE(none.seen.empty()) << "no token, no request";
}

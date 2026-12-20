// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
// The ANALYZE chain's enrich step on one set, against a transport that answers from a table and a waiter that
// waits no real time: empty fields filled, typed ones and the DJ's tags kept, Discogs styles of the vocabulary set
// as tags, one request a second, and every failure a note instead of a failed chain. Invented artists and titles.
#include "EnrichSet.h"
#include "ui/TinyA3mkv.h"

#include <a3t/Reader.h>
#include <a3t/Writer.h>

#include <gtest/gtest.h>

namespace
{
const std::string secretToken = "tok-EnrichSetSecret-7d1";

struct FakeWeb : HttpTransport
{
    // A request whose URL contains the key gets the response; the first key that matches wins.
    std::vector<std::pair<std::string, HttpResponse>> answers;
    std::vector<HttpRequest> seen;
    juce::StringArray* log = nullptr; // requests and waits in the order they came

    HttpResponse send(const HttpRequest& request) override
    {
        seen.push_back(request);
        if (log != nullptr)
            log->add(juce::String(request.url.find("musicbrainz.org") != std::string::npos ? "MB" : "DG"));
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

// A web the factory hands out: the test keeps looking at it.
struct SharedWeb : HttpTransport
{
    FakeWeb& web;
    explicit SharedWeb(FakeWeb& w) : web(w) {}
    HttpResponse send(const HttpRequest& request) override { return web.send(request); }
};

const char* searchJson = R"json({"recordings":[
  {"id":"11111111-1111-1111-1111-111111111111","score":100,"title":"Test Title"}]})json";

const char* recordingJson = R"json({"id":"11111111-1111-1111-1111-111111111111","title":"Test Title",
  "first-release-date":"2019-05-03","genres":[{"name":"house","count":4}],"isrcs":["QZABC1900001"],
  "releases":[{"title":"Test Album","date":"2019-05-03"}]})json";

const char* discogsJson = R"json({"results":[
  {"id":1,"title":"Test Artist - Test Album","year":"2019","genre":["Electronic"],
   "style":["Techno","Minimal","Dub Techno"],"label":["Test Label"],"catno":"TL001"}]})json";

struct EnrichSetFixture : ::testing::Test
{
    tiny::TempDir temp;
    juce::File home = temp.dir.getChildFile("home");
    FakeWeb web;
    juce::StringArray log;
    std::vector<int> waits;

    void SetUp() override
    {
        home.createDirectory();
        web.log = &log;
        web.answer("/ws/2/recording?", 200, searchJson);
        web.answer("/ws/2/recording/1111", 200, recordingJson);
        web.answer("api.discogs.com/database/search", 200, discogsJson);
    }

    enrichset::Place place()
    {
        enrichset::Place p;
        p.enabled = true;
        p.home = home;
        p.environment.set("DISCOGS_TOKEN", juce::String(secretToken));
        p.vocabularyFile = home.getChildFile(".local/share/a3-tunes/tags.json");
        p.makeTransport = [this] { return std::make_unique<SharedWeb>(web); };
        p.wait = [this](int ms) {
            waits.push_back(ms);
            log.add("wait " + juce::String(ms));
        };
        return p;
    }

    // "Test Artist - Test Title" with what the spec and `edit` give it.
    juce::File set(const tiny::Spec& base = {}, const std::function<void(a3t::TrackInfo&)>& edit = {})
    {
        auto spec = base;
        spec.title = "Test Title";
        spec.artist = "Test Artist";
        const auto file = tiny::write(temp.dir, "set", spec);
        if (edit)
        {
            auto data = a3t::openTrack(file).data;
            edit(data.track);
            data.revision += 1;
            const auto written = a3t::rewriteMetadata(file, data);
            EXPECT_TRUE(written.ok) << written.error;
        }
        return file;
    }

    static a3t::TrackInfo trackOf(const juce::File& file) { return a3t::openTrack(file).data.track; }

    static juce::MemoryBlock bytesOf(const juce::File& file)
    {
        juce::MemoryBlock bytes;
        file.loadFileAsData(bytes);
        return bytes;
    }

    enrichset::Enriched run(const juce::File& file, const enrichset::Place& where)
    {
        return enrichset::enrichSet(file, where, [] { return false; });
    }
    enrichset::Enriched run(const juce::File& file) { return run(file, place()); }
};
} // namespace

TEST_F(EnrichSetFixture, EmptyFieldsAreFilledFromDiscogsAndMusicBrainz)
{
    const auto file = set();
    const auto result = run(file);
    ASSERT_TRUE(result.enriched) << result.reason;
    const auto track = trackOf(file);
    EXPECT_EQ(track.genre, "Techno, Minimal, Dub Techno") << "the Discogs styles, as `a3tunes enrich` writes them";
    EXPECT_EQ(track.label, "Test Label");
    EXPECT_EQ(track.album, "Test Album");
    EXPECT_EQ(track.year, 2019);
    EXPECT_EQ(track.isrc, "QZABC1900001") << "MusicBrainz fills what Discogs does not know";
    EXPECT_TRUE(result.filled.contains("genre") && result.filled.contains("isrc")) << result.filled.joinIntoString(",");
}

TEST_F(EnrichSetFixture, TypedFieldsAreNeverReplaced)
{
    const auto file = set({}, [](a3t::TrackInfo& t) {
        t.genre = "My Genre";
        t.label = "My Label";
        t.year = 1999;
    });
    const auto result = run(file);
    ASSERT_TRUE(result.enriched) << result.reason;
    const auto track = trackOf(file);
    EXPECT_EQ(track.genre, "My Genre");
    EXPECT_EQ(track.label, "My Label");
    EXPECT_EQ(track.year, 1999);
    EXPECT_EQ(track.album, "Test Album") << "the empty one is filled";
    EXPECT_FALSE(result.filled.contains("genre"));
}

TEST_F(EnrichSetFixture, StylesTheVocabularyHasBecomeTagsAndTheDJsTagsStay)
{
    tiny::Spec spec;
    spec.myTags = {"Peak", "my own words"};
    const auto file = set(spec);
    const auto result = run(file);
    ASSERT_TRUE(result.enriched) << result.reason;
    EXPECT_EQ(trackOf(file).myTags, juce::StringArray({"Peak", "my own words", "Techno", "Minimal"}))
        << trackOf(file).myTags.joinIntoString("|");
    EXPECT_EQ(result.tagsAdded, juce::StringArray({"Techno", "Minimal"}));
    EXPECT_FALSE(place().vocabularyFile.exists()) << "the vocabulary is the GUI's: \"Dub Techno\" is not added to it";
}

TEST_F(EnrichSetFixture, ATagTheSetHasInAnyCaseIsNotSetTwice)
{
    tiny::Spec spec;
    spec.myTags = {"techno"};
    const auto file = set(spec);
    run(file);
    EXPECT_EQ(trackOf(file).myTags, juce::StringArray({"techno", "Minimal"}));
}

TEST_F(EnrichSetFixture, TheVocabularyIsReadFromItsFile)
{
    const auto vocabularyFile = place().vocabularyFile;
    tags::Vocabulary words(std::vector<tags::Group>{{"Styles", juce::StringArray{"Dub Techno"}}});
    juce::String error;
    ASSERT_TRUE(words.save(vocabularyFile, error)) << error;
    const auto file = set();
    run(file);
    EXPECT_EQ(trackOf(file).myTags, juce::StringArray({"Dub Techno"})) << "the file's vocabulary, not the defaults";
}

TEST(EnrichSetTags, OnlySuggestionsTheVocabularyHasBecomeTags)
{
    a3t::TrackInfo track;
    track.myTags = {"ACID"};
    const auto words = tags::Vocabulary::defaults();
    EXPECT_EQ(enrichset::tagsFromStyles(track, {"Acid", "Deep House", "Hard Groove", "deep house"}, words),
              juce::StringArray({"Deep House"}))
        << "Acid is set already, Hard Groove is no tag, the second Deep House is the first";
}

TEST_F(EnrichSetFixture, TheServicesAreAskedOnceASecond)
{
    const auto file = set();
    run(file);
    ASSERT_FALSE(log.isEmpty());
    EXPECT_TRUE(log[0].startsWith("wait ")) << "a set before may just have asked: " << log.joinIntoString(" | ");
    juce::String last;
    for (const auto& entry : log)
    {
        if (entry == "MB")
            EXPECT_NE(last, "MB") << "two MusicBrainz requests without a wait: " << log.joinIntoString(" | ");
        last = entry;
    }
    for (const auto ms : waits)
        EXPECT_GE(ms, 1000);
    EXPECT_GE(log.indexOf("MB"), 0);
    EXPECT_GE(log.indexOf("DG"), 0);
}

// No token set at all is a choice, not a fault of the set: skipped silently, the run says it once (noTokenHint).
TEST_F(EnrichSetFixture, WithoutATokenItIsSkippedSilentlyAndTheSetIsUnchanged)
{
    auto where = place();
    where.environment = {};
    const auto file = set();
    const auto before = bytesOf(file);
    const auto result = run(file, where);
    EXPECT_TRUE(result.noToken);
    EXPECT_FALSE(result.enriched);
    EXPECT_TRUE(result.note().isEmpty()) << result.note();
    EXPECT_TRUE(result.line().isEmpty()) << result.line();
    EXPECT_TRUE(web.seen.empty());
    EXPECT_EQ(bytesOf(file), before);
    EXPECT_EQ(enrichset::noTokenHint, juce::String("no Discogs token: metadata not looked up"));
}

// A token file that is there but cannot be used is a fault: a note on the set.
TEST_F(EnrichSetFixture, ATokenFileThatCannotBeUsedIsANote)
{
    auto where = place();
    where.environment = {};
    const auto tokenFile = home.getChildFile(".config/a3-tunes/discogs.token");
    tokenFile.getParentDirectory().createDirectory();
    ASSERT_TRUE(tokenFile.replaceWithText("   "));
    const auto result = run(set(), where);
    EXPECT_FALSE(result.noToken);
    EXPECT_FALSE(result.enriched);
    EXPECT_TRUE(result.note().startsWith("not enriched: ")) << result.note();
    EXPECT_TRUE(web.seen.empty());
}

TEST_F(EnrichSetFixture, AnHttpErrorIsANoteAndTheSetIsUnchanged)
{
    web.answers.clear();
    web.answer("musicbrainz.org", 503, "");
    web.answer("api.discogs.com", 500, "");
    const auto file = set();
    const auto before = bytesOf(file);
    const auto result = run(file);
    EXPECT_FALSE(result.enriched);
    EXPECT_TRUE(result.note().startsWith("not enriched: ")) << result.note();
    EXPECT_TRUE(result.note().contains("Discogs answered 500")) << result.note();
    EXPECT_EQ(bytesOf(file), before);
}

TEST_F(EnrichSetFixture, ARefusedTokenIsSaidWithoutTheToken)
{
    web.answers.clear();
    web.answer("/ws/2/recording?", 200, R"({"recordings":[]})");
    web.answer("api.discogs.com", 401, "");
    const auto result = run(set());
    EXPECT_FALSE(result.enriched);
    EXPECT_TRUE(result.note().contains("Discogs refused the token")) << result.note();
    EXPECT_FALSE(result.note().contains(juce::String(secretToken)));
    EXPECT_FALSE(result.line().contains(juce::String(secretToken)));
}

TEST_F(EnrichSetFixture, NoMatchIsANote)
{
    web.answers.clear();
    web.answer("/ws/2/recording?", 200, R"({"recordings":[]})");
    web.answer("api.discogs.com", 200, R"({"results":[]})");
    const auto result = run(set());
    EXPECT_FALSE(result.enriched);
    EXPECT_EQ(result.note(), "not enriched: no match");
}

TEST_F(EnrichSetFixture, OffItDoesNothing)
{
    auto where = place();
    where.enabled = false;
    const auto file = set();
    const auto before = bytesOf(file);
    const auto result = run(file, where);
    EXPECT_FALSE(result.ran);
    EXPECT_TRUE(result.line().isEmpty());
    EXPECT_TRUE(web.seen.empty());
    EXPECT_EQ(bytesOf(file), before);
}

TEST_F(EnrichSetFixture, TheLineNamesWhatWasFilledAndTheTagsSet)
{
    const auto result = run(set());
    EXPECT_TRUE(result.line().startsWith("metadata: ")) << result.line();
    EXPECT_TRUE(result.line().contains("tags Techno, Minimal set")) << result.line();
}

TEST(EnrichSetPlace, TheCliFindsTheVocabularyWhereTheGuiKeepsIt)
{
    const juce::File home("/home/someone");
    EXPECT_EQ(enrichset::defaultVocabularyFile(home),
              tags::vocabularyFileBeside(home.getChildFile(".local/share/a3-tunes/library.json")));
}

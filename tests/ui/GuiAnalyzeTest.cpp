// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
// ANALYZE in the library: the selected sets go through `a3tunes analyze`'s own path (analyzeLibrary) against
// the simulated server, one job a set with its four stems as one upload; the answer lands under "analyze"
// in the file, the list says ANALYZED, a failure comes back in plain words. A set built without an
// original (its track 0 silent) is an ordinary set here: analysed like any other, never a problem.
#include "ui/AnalyzeJob.h"
#include "ui/EditorSession.h"
#include "ui/LibraryList.h"
#include "ui/MainWindow.h"
#include "ui/Settings.h"
#include "ui/ShiftKey.h"
#include "ui/TabBar.h"
#include "ui/TransportBar.h"
#include "MessagePump.h"
#include "SeparationTestKit.h"
#include "TinyA3mkv.h"

#include <AnalyzeResult.h>
#include <AnalyzeStore.h>
#include <EnrichSet.h>
#include <SeparationServer.h>
#include <SeparationToken.h>

#include <a3t/Attachments.h>
#include <a3t/Reader.h>
#include <a3t/Sidecar.h>
#include <a3t/Writer.h>

#include <gtest/gtest.h>

#include <atomic>
#include <memory>

namespace
{
const juce::String serverToken = "sep-GuiAnalyzeToken-51f0e";

const char* analysisJson = R"({"schema": 1, "analyzer": {"name": "a3-analyze", "version": "1"},
  "tempo": {"bpm": 120.0, "confidence": 0.9}, "beats": [0.5, 1.0, 1.5, 2.0], "downbeats": [0.5],
  "events": [{"kind": "drop", "start": 2.5, "end": 4.5, "start_bar": 1, "end_bar": 2, "confidence": 0.95}],
  "cues": []})";

// 240 bpm, first beat at 0.5 s: bar n starts at 0.5 + n seconds. A drop at bar 10 in a 20 second set.
const char* dropAtBarTenJson = R"({"schema": 1, "analyzer": {"name": "a3-analyze", "version": "1"},
  "tempo": {"bpm": 240.0, "confidence": 0.9}, "beats": [0.5, 0.75, 1.0, 1.25], "downbeats": [0.5, 1.5, 2.5],
  "events": [{"kind": "drop", "start": 10.5, "end": 14.5, "start_bar": 10, "end_bar": 14, "confidence": 0.95}]})";

double barSeconds(int bar)
{
    return 0.5 + bar;
}

a3t::Event handShot(int stem, double beat)
{
    auto e = tiny::shot(stem, beat);
    e.origin = a3t::Origin::hand;
    return e;
}

a3t::Cue handCue(int slot, double seconds, const juce::String& name)
{
    a3t::Cue c;
    c.kind = a3t::Cue::Kind::hot;
    c.slot = slot;
    c.time = seconds;
    c.name = name;
    return c;
}

const a3t::Cue* hotCueOn(const std::vector<a3t::Cue>& cues, int slot)
{
    for (const auto& c : cues)
        if (c.kind == a3t::Cue::Kind::hot && c.slot == slot)
            return &c;
    return nullptr;
}

struct Rig
{
    tiny::TempDir temp;
    juce::File home = temp.dir.getChildFile("home");
    juce::File music = temp.dir.getChildFile("music");
    juce::File index = home.getChildFile(".local/share/a3-tunes/library.json");
    std::unique_ptr<SimSeparationService> sim =
        std::make_unique<SimSeparationService>(serverToken.toStdString(), separationkit::stems(), 1 << 20);
    separationkit::FakeClock clock;
    std::unique_ptr<MainWindow> window;

    Rig()
    {
        home.createDirectory();
        music.createDirectory();
        juce::String stored, problem;
        EXPECT_TRUE(saveSeparationEndpoint(home, "https://sep.example.org", stored, problem)) << problem;
        EXPECT_TRUE(saveSeparationToken(home, {serverToken}, problem)) << problem;
        sim->analysisJson = analysisJson;
    }

    ~Rig()
    {
        window.reset();
        uitest::pumpFor(20);
    }

    AnalyzePlace place()
    {
        AnalyzePlace p;
        p.home = home;
        p.makeClient = [this](const ServiceEndpoint& endpoint) -> std::unique_ptr<SeparationClient> {
            return std::make_unique<separationkit::SimClient>(*sim, endpoint, clock.timing(0));
        };
        return p;
    }

    juce::File set(const juce::String& name, bool noOriginal = false)
    {
        tiny::Spec spec;
        spec.seconds = 3.0;
        spec.noOriginal = noOriginal;
        return tiny::write(music, name, spec);
    }

    MainWindow& open()
    {
        SettingsPlace settings;
        settings.folder = settingsFolderIn(home);
        const auto p = place();
        settings.token.home = p.home;
        settings.token.makeClient = p.makeClient;
        settings.workRoot = temp.dir.getChildFile("work");
        window = std::make_unique<MainWindow>(music, index, settings);
        EXPECT_TRUE(uitest::pumpUntil([&] { return !window->scanning() && window->library().rowCount() > 0; }, 10000));
        return *window;
    }

    // A 20 second set at 240 bpm with a hand shot (stem 2, beat 20) and a hand cue on pad A at bar 16;
    // the server answers a drop at bar 10.
    juce::File handMadeSet(const juce::String& name)
    {
        sim->analysisJson = dropAtBarTenJson;
        tiny::Spec spec;
        spec.seconds = 20.0;
        spec.bpm = 240.0;
        spec.firstBeat = 0.5;
        spec.events = {handShot(2, 20.0)};
        spec.cues = {handCue(0, barSeconds(16), "MINE")};
        return tiny::write(music, name, spec);
    }

    // A 20 second set at 240 bpm (with `stems` stems) whose analysis `json` is stored already and that holds no
    // 3D event: a one upload stopped before its events (or, with "complete": false, before its final analysis).
    juce::File storedAnalysisNoEvents(const juce::String& name, const char* json, int stems = 4)
    {
        tiny::Spec spec;
        spec.seconds = 20.0;
        spec.bpm = 240.0;
        spec.firstBeat = 0.5;
        spec.stems = stems;
        const auto file = tiny::write(music, name, spec);
        const auto parsed = analyze::parse(juce::String(json));
        EXPECT_TRUE(std::holds_alternative<analyze::Result>(parsed));
        EXPECT_EQ(analyzestore::store(file, std::get<analyze::Result>(parsed)), juce::String());
        EXPECT_TRUE(played(file).events.empty());
        return file;
    }

    // The set as a deck plays it: the file with its sidecar laid over it.
    static a3t::A3tData played(const juce::File& file) { return a3t::openTrackWithSidecar(file).data; }

    bool analysed(const juce::File& file) const
    {
        return analyzestore::read(a3t::openTrack(file).data).has_value();
    }
};

struct Heard
{
    juce::StringArray progress;
    std::optional<AnalyzeReport> report;

    void listen(AnalyzeJob& job)
    {
        job.onProgress = [this](const juce::String& line) { progress.add(line); };
        job.onFinished = [this](const AnalyzeReport& r) { report = r; };
    }

    bool ended() { return uitest::pumpUntil([&] { return report.has_value(); }, 20000); }
};

bool soundsLikeAFault(const juce::String& text)
{
    for (const auto* word : {"silent", "silence", "no original", "without an original", "refused", "failed", "error",
                             "warning", "problem"})
        if (text.containsIgnoreCase(word))
            return true;
    return false;
}
} // namespace

TEST(AnalyzeJobTest, ASetIsAnalysedByOneJobAndItsAnswerStoredUnderAnalyze)
{
    Rig rig;
    const auto file = rig.set("a");
    AnalyzeJob job(rig.place());
    Heard heard;
    heard.listen(job);
    ASSERT_TRUE(job.start({file}));
    EXPECT_TRUE(job.busy());
    ASSERT_TRUE(heard.ended());
    EXPECT_FALSE(job.busy());
    EXPECT_TRUE(heard.report->ok) << heard.report->message;
    EXPECT_EQ(heard.report->analysed, 1);
    EXPECT_TRUE(rig.analysed(file));
    EXPECT_EQ(rig.sim->jobsCreated(), 1);
    EXPECT_FALSE(heard.progress.isEmpty()) << "the stages are reported while it runs";
    EXPECT_FALSE(heard.report->message.contains(serverToken));
}

TEST(AnalyzeJobTest, ANewlyAnalysedSetGetsItsThreeDEventsByRulesVFiveAndKeepsItsHandEvents)
{
    Rig rig;
    const auto file = rig.handMadeSet("a");
    AnalyzeJob job(rig.place());
    Heard heard;
    heard.listen(job);
    ASSERT_TRUE(job.start({file}));
    ASSERT_TRUE(heard.ended());
    ASSERT_TRUE(heard.report->ok) << heard.report->message;
    EXPECT_EQ(heard.report->eventsRenewed, 1);

    const auto events = Rig::played(file).events;
    const auto hand = std::find_if(events.begin(), events.end(), [](const a3t::Event& e) {
        return e.origin == a3t::Origin::hand && e.stem == 2 && e.beat == 20.0;
    });
    EXPECT_NE(hand, events.end()) << "the hand shot is kept";
    // Rules v5 answer the drop at bar 10; since step 3 (2026-12-21) a drop in a steady groove holds the drums still --
    // kick and backbeat snare share their stem -- so the tiny set's steady tones get no tops shot in the drop's bar.
    const auto drumsInTheDrop = std::find_if(events.begin(), events.end(), [](const a3t::Event& e) {
        return e.origin == a3t::Origin::prepared && e.stem == 1 && e.beat >= 40.0 && e.beat < 44.0;
    });
    EXPECT_EQ(drumsInTheDrop, events.end()) << "rules v5 hold the drums still at a drop in a steady groove";
    EXPECT_TRUE(heard.progress.joinIntoString("\n").contains("1 hand kept")) << heard.progress.joinIntoString("\n");
    EXPECT_TRUE(heard.report->message.contains("3D events")) << heard.report->message;
    EXPECT_EQ(a3t::openTrack(file).data.events, events) << "into the file itself: a copied set carries them";
    EXPECT_FALSE(a3t::sidecarFileFor(file).exists()) << "no sidecar for a set the rig never wrote one for";
}

TEST(AnalyzeJobTest, ANewlyAnalysedSetGetsHotCuesOnItsFreePadsAndItsOwnCueStays)
{
    Rig rig;
    const auto file = rig.handMadeSet("a");
    AnalyzeJob job(rig.place());
    Heard heard;
    heard.listen(job);
    ASSERT_TRUE(job.start({file}));
    ASSERT_TRUE(heard.ended());
    ASSERT_TRUE(heard.report->ok) << heard.report->message;
    EXPECT_EQ(heard.report->cuesSet, 2);

    const auto cues = Rig::played(file).cues;
    const auto* mine = hotCueOn(cues, 0);
    ASSERT_NE(mine, nullptr);
    EXPECT_EQ(mine->name, "MINE");
    EXPECT_DOUBLE_EQ(mine->time, barSeconds(16));
    const auto* intro = hotCueOn(cues, 1);
    const auto* drop = hotCueOn(cues, 2);
    ASSERT_NE(intro, nullptr);
    ASSERT_NE(drop, nullptr);
    EXPECT_EQ(intro->name, "INTRO");
    EXPECT_DOUBLE_EQ(intro->time, 0.0) << "the beat before the first sound: the sine sounds from the first sample, on beat -2";
    EXPECT_EQ(drop->name, "DROP");
    EXPECT_DOUBLE_EQ(drop->time, barSeconds(10));
    EXPECT_EQ(hotCueOn(cues, 3), nullptr);
    EXPECT_TRUE(heard.report->message.contains("2 hot cues")) << heard.report->message;
    EXPECT_EQ(a3t::openTrack(file).data.cues.size(), cues.size()) << "the cues are in the file itself";
    EXPECT_FALSE(a3t::sidecarFileFor(file).exists());
}

// The whole ANALYZE of a set as it comes (no sidecar, no json beside it): afterwards the .a3mkv alone holds its 3D
// events, hot cues and measured levels, and nothing lies beside it: the writers' lock is in the cache.
TEST(AnalyzeJobTest, ASetAloneEndsAloneWithItsEventsCuesAndLevelsInside)
{
    Rig rig;
    const auto file = rig.handMadeSet("a");
    const auto cuesBefore = a3t::openTrack(file).data.cues.size();
    ASSERT_EQ(rig.music.findChildFiles(juce::File::findFiles, true).size(), 1);
    AnalyzeJob job(rig.place());
    Heard heard;
    heard.listen(job);
    ASSERT_TRUE(job.start({file}));
    ASSERT_TRUE(heard.ended());
    ASSERT_TRUE(heard.report->ok) << heard.report->message;

    const auto own = a3t::openTrack(file);
    ASSERT_EQ(own.status, a3t::Status::ok);
    EXPECT_GT(own.data.events.size(), 1u) << "the prepared events beside the hand shot";
    EXPECT_EQ(own.data.cues.size(), cuesBefore + 2) << "the suggested hot cues";
    EXPECT_TRUE(a3t::readLevels(file).has_value()) << "the levels rules v5 measured";
    EXPECT_TRUE(analyzestore::read(own.data).has_value());
    EXPECT_TRUE(a3t::verifyTrack(file).ok);
    juce::StringArray names;
    for (const auto& f : rig.music.findChildFiles(juce::File::findFiles, true))
        names.add(f.getRelativePathFrom(rig.music));
    names.sort(false);
    EXPECT_EQ(names, juce::StringArray({"a.a3mkv"}))
        << "no lock, no .a3events.json, no .a3analysis.json, no way back left: " << names.joinIntoString(", ");
}

// A set on a deck is in use: the window shows it and may save it, so ANALYZE leaves its events and cues for later. No
// sidecar is made in the library to hold them.
TEST(AnalyzeJobTest, ASetInUseIsLeftForLaterAndNoSidecarIsMade)
{
    Rig rig;
    const auto file = rig.handMadeSet("a");
    const auto ownBefore = a3t::openTrack(file).data;
    AnalyzeJob job(rig.place());
    Heard heard;
    heard.listen(job);
    ASSERT_TRUE(job.start({file}, false, {file}));
    ASSERT_TRUE(heard.ended());
    ASSERT_TRUE(heard.report->ok) << heard.report->message;
    EXPECT_EQ(heard.report->eventsRenewed, 0);
    EXPECT_EQ(heard.report->cuesSet, 0);

    const auto own = a3t::openTrack(file).data;
    EXPECT_EQ(own.events, ownBefore.events) << "the file's own events are as the window read them";
    EXPECT_EQ(own.cues.size(), ownBefore.cues.size());
    EXPECT_FALSE(a3t::sidecarFileFor(file).exists());
    juce::StringArray names;
    for (const auto& f : rig.music.findChildFiles(juce::File::findFiles, true))
        names.add(f.getRelativePathFrom(rig.music));
    EXPECT_EQ(names, juce::StringArray({"a.a3mkv"})) << names.joinIntoString(", ");
}

// A cue model that failed on the server says so only in the answer's warnings: the status line shows them.
TEST(AnalyzeJobTest, TheServersWarningsShowInTheFinishedLine)
{
    Rig rig;
    rig.sim->analysisJson = R"({"schema": 1, "analyzer": {"name": "a3-analyze", "version": "1"},
      "tempo": {"bpm": 120.0, "confidence": 0.9}, "beats": [0.5, 1.0], "downbeats": [0.5], "events": [], "cues": [],
      "warnings": ["the cue model failed: out of memory"]})";
    const auto file = rig.set("a");
    AnalyzeJob job(rig.place());
    Heard heard;
    heard.listen(job);
    ASSERT_TRUE(job.start({file}));
    ASSERT_TRUE(heard.ended());
    EXPECT_TRUE(heard.report->ok) << heard.report->message;
    EXPECT_TRUE(heard.report->message.contains("1 analysed, with warnings: the cue model failed: out of memory"))
        << heard.report->message;
}

TEST(AnalyzeJobTest, WithoutWarningsTheFinishedLineNamesNone)
{
    Rig rig;
    const auto file = rig.set("a");
    AnalyzeJob job(rig.place());
    Heard heard;
    heard.listen(job);
    ASSERT_TRUE(job.start({file}));
    ASSERT_TRUE(heard.ended());
    EXPECT_FALSE(heard.report->message.contains("warning")) << heard.report->message;
}

namespace
{
// MusicBrainz and Discogs for the enrich step: a table's answers, on whichever thread asks.
struct LookupWeb : HttpTransport
{
    std::shared_ptr<std::atomic<int>> requests;
    explicit LookupWeb(std::shared_ptr<std::atomic<int>> count) : requests(std::move(count)) {}

    HttpResponse send(const HttpRequest& request) override
    {
        ++*requests;
        HttpResponse r;
        r.status = 200;
        if (request.url.find("/ws/2/recording?") != std::string::npos)
            r.body = R"({"recordings":[]})";
        else
            r.body = R"({"results":[{"id":1,"title":"Test Artist - Test Album","year":"2019","style":["Techno"],
                         "label":["Test Label"]}]})";
        return r;
    }
};

enrichset::Place enrichPlace(const juce::File& home, bool withToken, std::shared_ptr<std::atomic<int>> requests)
{
    enrichset::Place p;
    p.enabled = true;
    p.home = home;
    if (withToken)
        p.environment.set("DISCOGS_TOKEN", "dg-GuiAnalyzeSecret-3a9");
    p.makeTransport = [requests] { return std::make_unique<LookupWeb>(requests); };
    p.wait = [](int) {};
    return p;
}

juce::File namedSet(Rig& rig)
{
    tiny::Spec spec;
    spec.seconds = 3.0;
    spec.title = "Test Title";
    spec.artist = "Test Artist";
    spec.myTags = {"Peak"};
    return tiny::write(rig.music, "named", spec);
}
} // namespace

TEST(AnalyzeJobTest, ANewlyAnalysedSetIsEnrichedLastAndKeepsItsTags)
{
    Rig rig;
    const auto file = namedSet(rig);
    auto requests = std::make_shared<std::atomic<int>>(0);
    auto place = rig.place();
    place.enrich = enrichPlace(rig.home, true, requests);
    AnalyzeJob job(place);
    Heard heard;
    heard.listen(job);
    ASSERT_TRUE(job.start({file}));
    ASSERT_TRUE(heard.ended());
    ASSERT_TRUE(heard.report->ok) << heard.report->message;
    EXPECT_GT(requests->load(), 0);
    EXPECT_EQ(heard.report->enriched, 1);
    EXPECT_EQ(heard.report->tagsSet, 1);
    const auto track = a3t::openTrack(file).data.track;
    EXPECT_EQ(track.label, "Test Label");
    EXPECT_EQ(track.myTags, juce::StringArray({"Peak", "Techno"}));
    EXPECT_TRUE(rig.analysed(file)) << "the analysis stays in the file the step rewrote";
    EXPECT_TRUE(heard.report->message.contains("1 tag set")) << heard.report->message;
    EXPECT_FALSE(heard.report->message.contains("dg-GuiAnalyzeSecret-3a9"));
    EXPECT_TRUE(heard.progress.joinIntoString("\n").contains("named.a3mkv: metadata: ")) << heard.progress.joinIntoString("\n");
}

// No token: no line per set, one hint for the run.
TEST(AnalyzeJobTest, WithoutADiscogsTokenTheRunSucceedsAndSaysItOnce)
{
    Rig rig;
    const auto first = namedSet(rig);
    tiny::Spec spec;
    spec.seconds = 3.0;
    const auto second = tiny::write(rig.music, "second", spec);
    auto requests = std::make_shared<std::atomic<int>>(0);
    auto place = rig.place();
    place.enrich = enrichPlace(rig.home, false, requests);
    AnalyzeJob job(place);
    Heard heard;
    heard.listen(job);
    ASSERT_TRUE(job.start({first, second}));
    ASSERT_TRUE(heard.ended());
    EXPECT_TRUE(heard.report->ok) << heard.report->message;
    EXPECT_EQ(heard.report->analysed, 2);
    EXPECT_EQ(heard.report->enriched, 0);
    EXPECT_EQ(requests->load(), 0);
    EXPECT_TRUE(heard.report->notEnriched.isEmpty()) << heard.report->notEnriched.joinIntoString("\n");
    EXPECT_TRUE(heard.report->noDiscogsToken);
    const auto& message = heard.report->message;
    const auto at = message.indexOf("no Discogs token: metadata not looked up");
    EXPECT_GE(at, 0) << message;
    EXPECT_LT(message.indexOf(at + 1, "no Discogs token"), 0) << "once: " << message;
    EXPECT_FALSE(message.contains("not enriched")) << message;
    for (const auto& line : heard.progress)
        EXPECT_FALSE(line.contains("Discogs") || line.contains("enriched")) << line;
    EXPECT_TRUE(rig.analysed(first));
    EXPECT_TRUE(rig.analysed(second));
}

// With a token a failure is the set's own: a note per set.
TEST(AnalyzeJobTest, WithATokenAFailedLookupIsANoteOnTheSet)
{
    Rig rig;
    tiny::Spec spec;
    spec.seconds = 3.0; // "Tiny": the services know no such track
    const auto file = tiny::write(rig.music, "plain", spec);
    auto requests = std::make_shared<std::atomic<int>>(0);
    auto place = rig.place();
    place.enrich = enrichPlace(rig.home, true, requests);
    AnalyzeJob job(place);
    Heard heard;
    heard.listen(job);
    ASSERT_TRUE(job.start({file}));
    ASSERT_TRUE(heard.ended());
    EXPECT_TRUE(heard.report->ok) << heard.report->message;
    ASSERT_EQ(heard.report->notEnriched.size(), 1);
    EXPECT_EQ(heard.report->notEnriched[0], "plain.a3mkv: no match");
    EXPECT_TRUE(heard.report->message.contains("1 not enriched: no match")) << heard.report->message;
    EXPECT_FALSE(heard.report->noDiscogsToken);
}

TEST(AnalyzeJobTest, AnAlreadyAnalysedSetIsSkippedAndKeepsItsEventsUnlessForced)
{
    Rig rig;
    const auto file = rig.handMadeSet("a");
    AnalyzeJob job(rig.place());
    Heard first;
    first.listen(job);
    ASSERT_TRUE(job.start({file}));
    ASSERT_TRUE(first.ended());
    ASSERT_EQ(rig.sim->jobsCreated(), 1);

    Heard skipped;
    skipped.listen(job);
    ASSERT_TRUE(job.start({file}));
    ASSERT_TRUE(skipped.ended());
    EXPECT_EQ(rig.sim->jobsCreated(), 1);
    EXPECT_EQ(skipped.report->skipped, 1);
    EXPECT_EQ(skipped.report->eventsRenewed, 0);
    EXPECT_EQ(skipped.report->cuesSet, 0);

    Heard forced;
    forced.listen(job);
    ASSERT_TRUE(job.start({file}, true));
    ASSERT_TRUE(forced.ended());
    EXPECT_TRUE(forced.report->ok) << forced.report->message;
    EXPECT_EQ(rig.sim->jobsCreated(), 2);
    EXPECT_EQ(forced.report->analysed, 1);
    EXPECT_EQ(forced.report->eventsRenewed, 1);
    EXPECT_EQ(forced.report->cuesSet, 0) << "every place the analysis offers holds a cue already";
    const auto cues = Rig::played(file).cues;
    EXPECT_EQ(hotCueOn(cues, 3), nullptr) << "no cue twice";
}

// A one upload whose stage 2 stopped after the stems and the final analysis, before the 3D events: ANALYZE asks the
// server nothing (the set is analysed) and makes the events the set lacks.
TEST(AnalyzeJobTest, AnAnalysedSetWithoutThreeDEventsGetsThemWithoutAskingTheServer)
{
    Rig rig;
    const auto file = rig.storedAnalysisNoEvents("a", dropAtBarTenJson);
    AnalyzeJob job(rig.place());
    Heard heard;
    heard.listen(job);
    ASSERT_TRUE(job.start({file}));
    ASSERT_TRUE(heard.ended());
    EXPECT_TRUE(heard.report->ok) << heard.report->message;
    EXPECT_EQ(rig.sim->jobsCreated(), 0) << "an analysed set is not analysed again";
    EXPECT_EQ(heard.report->skipped, 1);
    EXPECT_EQ(heard.report->eventsAdded, 1);
    EXPECT_FALSE(Rig::played(file).events.empty()) << "rules v5 made its events";
    EXPECT_TRUE(heard.report->message.contains("3D events added to 1 set that had none")) << heard.report->message;
}

// Stage 2 stopped after the stems went in, before the final analysis: the set holds the job's grid only
// ("complete": false). ANALYZE analyses its stems and finishes it.
TEST(AnalyzeJobTest, ASetWithStemsAndOnlyThePrepareJobsGridIsAnalysedAndFinished)
{
    Rig rig;
    const auto file = rig.storedAnalysisNoEvents("a", R"({"schema": 1, "analyzer": {"name": "a3-analyze", "version": "1"},
      "tempo": {"bpm": 240.0, "confidence": 0.9}, "beats": [0.5, 0.75, 1.0, 1.25], "downbeats": [0.5, 1.5, 2.5],
      "events": [], "complete": false})");
    rig.sim->analysisJson = dropAtBarTenJson;
    AnalyzeJob job(rig.place());
    Heard heard;
    heard.listen(job);
    ASSERT_TRUE(job.start({file}));
    ASSERT_TRUE(heard.ended());
    EXPECT_TRUE(heard.report->ok) << heard.report->message;
    EXPECT_EQ(rig.sim->jobsCreated(), 1);
    EXPECT_EQ(heard.report->analysed, 1);
    EXPECT_EQ(heard.report->eventsRenewed, 1);
    const auto stored = analyzestore::read(a3t::openTrack(file).data);
    ASSERT_TRUE(stored.has_value());
    EXPECT_TRUE(stored->complete) << "the final analysis is stored";
}

// The original alone with the job's grid is a set whose stems are missing: adding them is the drop's work, not
// ANALYZE's, and nothing is asked of the server.
TEST(AnalyzeJobTest, AnOriginalOnlySetWithTheJobsGridStaysSkipped)
{
    Rig rig;
    const auto file = rig.storedAnalysisNoEvents("a", R"({"schema": 1, "analyzer": {"name": "a3-analyze", "version": "1"},
      "tempo": {"bpm": 240.0, "confidence": 0.9}, "beats": [0.5, 0.75, 1.0, 1.25], "downbeats": [0.5, 1.5, 2.5],
      "events": [], "complete": false})", 0);
    AnalyzeJob job(rig.place());
    Heard heard;
    heard.listen(job);
    ASSERT_TRUE(job.start({file}));
    ASSERT_TRUE(heard.ended());
    EXPECT_TRUE(heard.report->ok) << heard.report->message;
    EXPECT_EQ(rig.sim->jobsCreated(), 0);
    EXPECT_EQ(heard.report->skipped, 1);
    EXPECT_EQ(heard.report->eventsAdded, 0);
}

// The library's ANALYZE checks every selected set's 3D events, whatever else it skips, and says per set what it found.
TEST(AnalyzeJobTest, EverySelectedSetSaysWhetherItsEventsWereAddedOrPresent)
{
    Rig rig;
    const auto bare = rig.storedAnalysisNoEvents("bare", dropAtBarTenJson);
    const auto done = rig.storedAnalysisNoEvents("done", dropAtBarTenJson);
    a3t::Sidecar handMade;
    handMade.basedOnUuid = a3t::openTrack(done).data.uuid;
    handMade.basedOnRevision = a3t::openTrack(done).data.revision;
    handMade.events = std::vector<a3t::Event>{handShot(2, 20.0)};
    ASSERT_TRUE(a3t::saveSidecar(a3t::sidecarFileFor(done), handMade));
    const auto original = rig.storedAnalysisNoEvents("original", dropAtBarTenJson, 0);
    AnalyzeJob job(rig.place());
    Heard heard;
    heard.listen(job);
    ASSERT_TRUE(job.start({bare, done, original}));
    ASSERT_TRUE(heard.ended());
    EXPECT_TRUE(heard.report->ok) << heard.report->message;
    EXPECT_EQ(rig.sim->jobsCreated(), 0);
    EXPECT_EQ(heard.report->sets, juce::StringArray({"bare.a3mkv: events added", "done.a3mkv: skipped, events present",
                                                     "original.a3mkv: skipped, no stems, no 3D events"}))
        << heard.report->sets.joinIntoString("\n");
    const auto events = Rig::played(done).events;
    ASSERT_EQ(events.size(), 1u) << "a set with events (here only in its sidecar) is not touched";
    EXPECT_EQ(events[0].origin, a3t::Origin::hand);
}

TEST(AnalyzeJobTest, ASetBuiltWithoutAnOriginalIsAnalysedLikeAnyOtherWithoutAWordOfAFault)
{
    Rig rig;
    const auto file = rig.set("stems-only", true);
    AnalyzeJob job(rig.place());
    Heard heard;
    heard.listen(job);
    ASSERT_TRUE(job.start({file}));
    ASSERT_TRUE(heard.ended());
    EXPECT_TRUE(heard.report->ok) << heard.report->message;
    EXPECT_TRUE(rig.analysed(file));
    EXPECT_EQ(rig.sim->jobsCreated(), 1);
    EXPECT_FALSE(soundsLikeAFault(heard.report->message)) << heard.report->message;
    for (const auto& line : heard.progress)
        EXPECT_FALSE(soundsLikeAFault(line)) << line;
}

TEST(AnalyzeJobTest, WithoutAServerSetTheFailureIsInPlainWordsAndTheFileStaysAsItWas)
{
    Rig rig;
    const auto file = rig.set("a");
    separationEndpointFile(rig.home).deleteFile();
    juce::MemoryBlock before;
    file.loadFileAsData(before);
    AnalyzeJob job(rig.place());
    Heard heard;
    heard.listen(job);
    ASSERT_TRUE(job.start({file}));
    ASSERT_TRUE(heard.ended());
    EXPECT_FALSE(heard.report->ok);
    EXPECT_TRUE(heard.report->message.isNotEmpty());
    EXPECT_FALSE(heard.report->message.contains("a3tunes analyze:")) << heard.report->message;
    juce::MemoryBlock after;
    file.loadFileAsData(after);
    EXPECT_EQ(before, after);
}

TEST(AnalyzeJobTest, AServerThatDoesNotAnswerSaysSo)
{
    Rig rig;
    const auto file = rig.set("a");
    rig.sim->before = [](const SimRequest&, int) -> std::optional<SimResponse> {
        SimResponse gone;
        gone.dropBeforeAnswer = true;
        return gone;
    };
    AnalyzeJob job(rig.place());
    Heard heard;
    heard.listen(job);
    ASSERT_TRUE(job.start({file}));
    ASSERT_TRUE(heard.ended());
    EXPECT_FALSE(heard.report->ok);
    EXPECT_TRUE(heard.report->message.isNotEmpty());
    EXPECT_FALSE(rig.analysed(file));
}

TEST(AnalyzeJobTest, ASecondStartWhileOneRunsIsRefusedAndNothingIsEmpty)
{
    Rig rig;
    const auto file = rig.set("a");
    AnalyzeJob job(rig.place());
    Heard heard;
    heard.listen(job);
    EXPECT_FALSE(job.start({})) << "nothing to analyse";
    ASSERT_TRUE(job.start({file}));
    EXPECT_FALSE(job.start({file}));
    ASSERT_TRUE(heard.ended());
}

TEST(GuiAnalyze, TheLibrarysAnalyzeKeyAnalysesTheSelectedSetAndTheListSaysAnalyzed)
{
    Rig rig;
    const auto file = rig.set("a");
    auto& window = rig.open();
    auto& library = window.library();
    EXPECT_FALSE(library.analyzeKey().isEnabled()) << "nothing selected";
    library.selectRow(0);
    ASSERT_TRUE(library.analyzeKey().isEnabled());
    library.analyzeKey().triggerClick();
    ASSERT_TRUE(uitest::pumpUntil([&] { return window.status().contains("1 analysed"); }, 20000)) << window.status();
    EXPECT_TRUE(rig.analysed(file));
    ASSERT_TRUE(uitest::pumpUntil([&] { return library.textAt(0, LibraryList::status).contains("ANALYZED"); }, 10000))
        << library.textAt(0, LibraryList::status);
}

// The window turns the chain's enrich step on: without a Discogs token its note reaches the status line.
TEST(GuiAnalyze, WithoutADiscogsTokenTheStatusLineHintsAtItOnce)
{
    Rig rig;
    rig.set("a");
    auto& window = rig.open();
    window.library().selectRow(0);
    window.library().analyzeKey().triggerClick();
    ASSERT_TRUE(uitest::pumpUntil([&] { return window.status().contains("1 analysed"); }, 20000)) << window.status();
    EXPECT_TRUE(window.status().contains("no Discogs token: metadata not looked up")) << window.status();
    EXPECT_FALSE(window.status().contains("not enriched")) << window.status();
}

namespace
{
// Whether `c` and every parent up to `root` is visible: what a user sees, not what a test can trigger.
bool visibleUpTo(const juce::Component& c, const juce::Component& root)
{
    for (auto* p = &c; p != nullptr; p = p->getParentComponent())
    {
        if (!p->isVisible())
            return false;
        if (p == &root)
            return true;
    }
    return false;
}

// Presses `key` as a user can: only when it is what the window has at its middle (not covered, not off the
// window). JUCE's Button asks the real mouse whether it is over it, so the press itself is triggerClick.
void pressWhereItIsSeen(juce::Component& root, juce::Button& key)
{
    const auto at = root.getLocalArea(&key, key.getLocalBounds()).getCentre();
    ASSERT_TRUE(root.getLocalBounds().contains(at)) << "the key is on the window";
    ASSERT_EQ(root.getComponentAt(at), &key) << "the key is what a click there hits";
    key.triggerClick();
}
} // namespace

// 2026-12-20: the library is used on the PLAY page: ANALYZE stands in its strip there, beside REFRESH, seen and
// pressed as a user does (it was hidden in the PLAY browser, so only a test's triggerClick ever reached it).
TEST(GuiAnalyze, AnalyzeIsSeenAndPressedInThePlayPagesLibrary)
{
    Rig rig;
    const auto file = rig.set("a");
    auto& window = rig.open();
    window.tabBar().select(tabs::Tab::play);
    auto& library = window.library();
    auto& content = *window.getContentComponent();
    for (const auto size : {juce::Point<int>{1920, 1080}, juce::Point<int>{1366, 768}})
    {
        window.setSize(size.x, size.y);
        const auto where = juce::String(size.x) + "x" + juce::String(size.y);
        ASSERT_TRUE(library.isPlayBrowser()) << where;
        auto& analyze = library.analyzeKey();
        auto& refresh = library.refreshKey();
        EXPECT_TRUE(visibleUpTo(analyze, content)) << "ANALYZE seen, " << where;
        EXPECT_TRUE(visibleUpTo(refresh, content)) << "REFRESH seen, " << where;
        EXPECT_FALSE(analyze.getBounds().isEmpty()) << where;
        EXPECT_TRUE(library.stripArea().contains(analyze.getBounds())) << where;
        EXPECT_TRUE(library.stripArea().contains(refresh.getBounds())) << where;
        EXPECT_FALSE(analyze.getBounds().intersects(refresh.getBounds())) << where;
        EXPECT_GT(analyze.getX(), library.searchBox().getRight()) << where;
        EXPECT_EQ(analyze.findColour(juce::TextButton::buttonColourId), refresh.findColour(juce::TextButton::buttonColourId))
            << "one key face, " << where;
    }
    library.selectRow(0);
    ASSERT_TRUE(library.analyzeKey().isEnabled());
    pressWhereItIsSeen(content, library.analyzeKey());
    ASSERT_TRUE(uitest::pumpUntil([&] { return window.status().contains("1 analysed"); }, 20000)) << window.status();
    EXPECT_TRUE(rig.analysed(file));
}

TEST(GuiAnalyze, ShiftAndAnalyzeAnalysesASetAgainThatHoldsAnAnalysis)
{
    Rig rig;
    rig.set("a");
    auto& window = rig.open();
    auto& library = window.library();
    library.selectRow(0);
    library.analyzeKey().triggerClick();
    ASSERT_TRUE(uitest::pumpUntil([&] { return window.status().contains("1 analysed"); }, 20000)) << window.status();
    ASSERT_EQ(rig.sim->jobsCreated(), 1);

    library.analyzeKey().triggerClick();
    ASSERT_TRUE(uitest::pumpUntil([&] { return window.status().contains("1 skipped"); }, 20000)) << window.status();
    EXPECT_EQ(rig.sim->jobsCreated(), 1) << "without SHIFT an analysed set is skipped";

    window.shiftKey().state().toggle();
    library.analyzeKey().triggerClick();
    ASSERT_TRUE(uitest::pumpUntil([&] { return rig.sim->jobsCreated() == 2 && window.status().contains("1 analysed"); },
                                  20000))
        << window.status();
    EXPECT_FALSE(window.shiftKey().state().latched()) << "the press used SHIFT up";
}

TEST(GuiAnalyze, AFailureShowsAsTheWindowsProblemInPlainWords)
{
    Rig rig;
    rig.set("a");
    auto& window = rig.open();
    separationEndpointFile(rig.home).deleteFile();
    window.library().selectRow(0);
    window.library().analyzeKey().triggerClick();
    ASSERT_TRUE(uitest::pumpUntil([&] { return window.status().contains("ANALYZE"); }, 20000)) << window.status();
    ASSERT_TRUE(uitest::pumpUntil([&] { return window.status().contains(" | "); }, 20000)) << window.status();
    EXPECT_FALSE(window.status().contains("a3tunes analyze:")) << window.status();
}

TEST(GuiAnalyze, ASetWithoutAnOriginalOpensWithoutAProblemAndOriginalIsGreyed)
{
    Rig rig;
    const auto file = rig.set("stems-only", true);
    auto& window = rig.open();
    window.openFile(file);
    ASSERT_TRUE(uitest::pumpUntil([&] { return window.session().track() != nullptr && !window.session().loading(); }));
    uitest::pumpFor(50);
    EXPECT_FALSE(window.status().contains(" | ")) << window.status();
    EXPECT_FALSE(soundsLikeAFault(window.status())) << window.status();
    EXPECT_FALSE(window.transport().originalAvailable());
    EXPECT_TRUE(window.transport().stemsAvailable());
    EXPECT_EQ(window.transport().shownMode(), StripMode::stems);
}

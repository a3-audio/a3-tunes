// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
// A folder of originals dropped on the window, against the simulated server: asked once, then every track
// separated and analysed (the ANALYZE chain: the server's analysis, rules v5 events, hot cues) into the
// library's sub-folders as dropped, one after another, without another question. A failed track never stops
// the run; the failures are listed once at the end; a second drop of the same folder does only what is missing.
#include "ui/EditorSession.h"
#include "ui/LibraryList.h"
#include "ui/MainWindow.h"
#include "ui/OriginalOnlyBar.h"
#include "ui/SeparationQueue.h"
#include "ui/Settings.h"
#include "MessagePump.h"
#include "SeparationTestKit.h"
#include "TinyA3mkv.h"

#include <AnalyzeStore.h>
#include <SeparationServer.h>
#include <SeparationToken.h>

#include <a3t/Reader.h>

#include <gtest/gtest.h>

#include <atomic>

namespace
{
const juce::String serverToken = "sep-GuiDropFolderToken-4e7a1";
constexpr double grooveSeconds = 2.0; // as long as the simulated server's stems

// The prepare job's two documents for the 2 s groove: the grid while it runs, then the whole analysis.
const char* gridJson = R"({"schema": 1, "analyzer": {"name": "a3-analyze", "version": "1"},
  "tempo": {"bpm": 120.0, "confidence": 0.9}, "beats": [0.0, 0.5, 1.0, 1.5], "downbeats": [0.0],
  "events": [], "cues": [], "complete": false})";
const char* analysisJson = R"({"schema": 1, "analyzer": {"name": "a3-analyze", "version": "1"},
  "tempo": {"bpm": 120.0, "confidence": 0.9}, "beats": [0.0, 0.5, 1.0, 1.5], "downbeats": [0.0],
  "events": [{"kind": "drop", "start": 0.0, "end": 2.0, "start_bar": 0, "end_bar": 1, "confidence": 0.95}],
  "cues": [], "complete": true})";

juce::FileDragAndDropTarget* dropTargetAbove(juce::Component& component)
{
    for (auto* c = &component; c != nullptr; c = c->getParentComponent())
        if (auto* target = dynamic_cast<juce::FileDragAndDropTarget*>(c))
            return target;
    return nullptr;
}

struct Rig
{
    tiny::TempDir temp;
    juce::File home = temp.dir.getChildFile("home");
    juce::File music = temp.dir.getChildFile("music");
    juce::File drops = temp.dir.getChildFile("drops");
    juce::File work = temp.dir.getChildFile("work");
    juce::File index = home.getChildFile(".local/share/a3-tunes/library.json");
    std::unique_ptr<SimSeparationService> sim =
        std::make_unique<SimSeparationService>(serverToken.toStdString(), separationkit::stems(), 1 << 20);
    separationkit::FakeClock clock;
    std::unique_ptr<MainWindow> window;
    juce::StringArray statusLog, questions, reports;
    int noticeAsked = 0, collisionAsked = 0;
    std::atomic<bool> polling{false}, release{false};

    Rig()
    {
        home.createDirectory();
        music.createDirectory();
        drops.createDirectory();
        work.createDirectory();
        juce::String stored, problem;
        EXPECT_TRUE(saveSeparationEndpoint(home, "https://sep.example.org", stored, problem)) << problem;
        EXPECT_TRUE(saveSeparationToken(home, {serverToken}, problem)) << problem;
        sim->gridJson = gridJson;
        sim->analysisJson = analysisJson;
    }

    ~Rig()
    {
        release = true;
        window.reset();
        uitest::pumpFor(20);
    }

    MainWindow& open()
    {
        SettingsPlace place;
        place.folder = settingsFolderIn(home);
        place.token.home = home;
        place.token.makeClient = [this](const ServiceEndpoint& endpoint) -> std::unique_ptr<SeparationClient> {
            return std::make_unique<separationkit::SimClient>(*sim, endpoint, clock.timing(0));
        };
        place.workRoot = work;
        window = std::make_unique<MainWindow>(music, index, place);
        window->onStatus = [this](const juce::String& text) { statusLog.add(text); };
        window->askNotice = [this](const juce::String&, std::function<void(bool)> reply) {
            ++noticeAsked;
            reply(true);
        };
        window->askCollision = [this](const juce::String&, std::function<void(std::optional<PlaceChoice>)> reply) {
            ++collisionAsked;
            reply(std::nullopt);
        };
        window->askToQueue = [this](const juce::String& question, std::function<void(bool)> reply) {
            questions.add(question);
            reply(true);
        };
        window->tellReport = [this](const juce::String& title, const juce::String& text) {
            reports.add(title + "\n" + text);
        };
        EXPECT_TRUE(uitest::pumpUntil([&] { return !window->scanning(); }, 10000));
        return *window;
    }

    juce::File groove(const juce::String& relative, double seconds = grooveSeconds) const
    {
        const auto file = drops.getChildFile(relative);
        file.getParentDirectory().createDirectory();
        EXPECT_TRUE(testaudio::writeGrooveMix(file, seconds, {44100.0, 2, 24, false})) << relative;
        return file;
    }

    void drop(const juce::File& folder)
    {
        const juce::StringArray paths{folder.getFullPathName()};
        auto* target = dropTargetAbove(window->library());
        ASSERT_NE(target, nullptr);
        ASSERT_TRUE(target->isInterestedInFileDrag(paths));
        target->fileDragEnter(paths, 10, 10);
        target->filesDropped(paths, 12, 12);
    }

    bool runEnded(int timeoutMs = 120000)
    {
        return uitest::pumpUntil([&] { return !window->separation().busy(); }, timeoutMs);
    }

    juce::StringArray musicSets() const
    {
        juce::StringArray names;
        for (const auto& f : music.findChildFiles(juce::File::findFiles, true, "*.a3mkv", juce::File::FollowSymlinks::no))
            names.add(f.getRelativePathFrom(music));
        names.sort(false);
        return names;
    }

    static bool analysed(const juce::File& set) { return analyzestore::read(a3t::openTrack(set).data).has_value(); }

    // Prepare and analyze jobs the server was asked to make, by kind.
    int jobsOfKind(const juce::String& kind) const
    {
        int count = 0;
        for (const auto& request : sim->requests())
            if (request.method == "POST" && request.path == "/v1/jobs")
            {
                const auto body = juce::JSON::parse(juce::String(request.body));
                const auto made = body.hasProperty("kind") ? body["kind"].toString() : juce::String("separate");
                count += made == kind ? 1 : 0;
            }
        return count;
    }

    void holdThePolls()
    {
        sim->pollsRunning = 1000000;
        sim->before = [this](const SimRequest& request, int) -> std::optional<SimResponse> {
            if (request.method == "GET" && request.path.rfind("/v1/jobs/", 0) == 0
                && request.path.find("/stems/") == std::string::npos)
            {
                polling = true;
                for (int waited = 0; !release.load() && waited < 20000; waited += 2)
                    juce::Thread::sleep(2);
            }
            return std::nullopt;
        };
    }

    bool savedSettingsNoticeSeen() const
    {
        return loadSettings(settingsFileIn(settingsFolderIn(home))).settings.separationNoticeSeen;
    }

    void expectNoToken()
    {
        juce::StringArray texts(statusLog);
        texts.addArray(questions);
        texts.addArray(reports);
        texts.add(window->originalOnlyBar().text());
        texts.add(window->status());
        for (const auto& text : texts)
            EXPECT_FALSE(text.contains(serverToken)) << text;
    }
};
} // namespace

TEST(GuiDropFolder, AFolderIsAskedOnceAndEndsAsAnalysedSetsInItsSubfolders)
{
    Rig rig;
    rig.open();
    rig.groove("Techno/A.wav");
    rig.groove("Techno/Deep/B.wav");
    rig.drops.getChildFile("Techno/cover.jpg").replaceWithText("not audio");
    rig.drop(rig.drops.getChildFile("Techno"));

    ASSERT_EQ(rig.questions.size(), 1) << "one confirmation before the start";
    const auto& question = rig.questions[0];
    EXPECT_TRUE(question.contains("Separate and analyse 2 tracks")) << question;
    EXPECT_TRUE(question.contains("GPU s")) << "the summed cost estimate: " << question;
    EXPECT_TRUE(question.contains("Estimate only")) << "the one-time notice rides on the one question: " << question;
    EXPECT_EQ(rig.noticeAsked, 0);
    EXPECT_TRUE(rig.window->separation().busy());
    EXPECT_EQ(rig.window->session().track(), nullptr) << "a dropped folder opens nothing";

    ASSERT_TRUE(rig.runEnded());
    EXPECT_EQ(rig.musicSets(), juce::StringArray({"Techno/A.a3mkv", "Techno/Deep/B.a3mkv"}));
    for (const auto& name : rig.musicSets())
    {
        const auto set = rig.music.getChildFile(name);
        EXPECT_TRUE(Rig::analysed(set)) << name << ": the server's analysis is in it";
        const auto opened = a3t::openTrack(set);
        EXPECT_EQ(opened.layout.audioTracks, 5) << name << ": the original is in the set";
    }
    EXPECT_EQ(rig.jobsOfKind("prepare"), 2) << "one job a track";
    EXPECT_EQ(rig.jobsOfKind("analyze"), 0) << "no second upload";
    EXPECT_EQ(rig.sim->uploads().size(), 2u);
    EXPECT_EQ(rig.collisionAsked, 0) << "no further questions during the run";
    EXPECT_TRUE(rig.reports.isEmpty()) << "no Discogs token opens no report: " << rig.reports.joinIntoString("\n");
    EXPECT_TRUE(rig.window->status().contains("no Discogs token: metadata not looked up")) << rig.window->status();
    for (const auto& line : rig.statusLog)
        EXPECT_FALSE(line.containsIgnoreCase("failed") || line.contains("not analysed") || line.contains("silent"))
            << "an original-only input is no problem: " << line;
    EXPECT_TRUE(rig.window->status().contains("2 tracks: 2 finished")) << rig.window->status();
    EXPECT_TRUE(rig.savedSettingsNoticeSeen());
    rig.expectNoToken();
}

TEST(GuiDropFolder, ASecondDropOfTheSameFolderPaysNothingTwice)
{
    Rig rig;
    rig.open();
    rig.groove("Techno/A.wav");
    rig.drop(rig.drops.getChildFile("Techno"));
    ASSERT_TRUE(rig.runEnded());
    const auto requests = rig.sim->requests().size();

    rig.drop(rig.drops.getChildFile("Techno"));
    EXPECT_EQ(rig.questions.size(), 1) << "nothing left to do, nothing asked";
    EXPECT_FALSE(rig.window->separation().busy());
    EXPECT_EQ(rig.sim->requests().size(), requests) << "the server is not asked again";
    EXPECT_TRUE(rig.window->status().contains("Nothing to do")) << rig.window->status();
    EXPECT_TRUE(rig.window->status().contains("1 already in the library")) << rig.window->status();
}

TEST(GuiDropFolder, StemsThatDidNotComeLeaveThePlayableSetAndTheNextDropAddsThem)
{
    Rig rig;
    rig.sim->jobFailures = {{"separation_failed", false}, {"separation_failed", false}};
    rig.open();
    rig.groove("Techno/A.wav");
    rig.groove("Techno/B.wav");
    rig.drop(rig.drops.getChildFile("Techno"));
    ASSERT_TRUE(rig.runEnded());
    EXPECT_EQ(rig.musicSets(), juce::StringArray({"Techno/A.a3mkv", "Techno/B.a3mkv"})) << "the sets of stage 1 stay";
    for (const auto& name : rig.musicSets())
        EXPECT_EQ(a3t::openTrack(rig.music.getChildFile(name)).layout.audioTracks, 1) << name << ": the original, playable";
    ASSERT_EQ(rig.reports.size(), 1) << "the problems, once, at the end";
    EXPECT_TRUE(rig.reports[0].contains("A.wav: stems missing: ")) << rig.reports[0];
    EXPECT_TRUE(rig.reports[0].contains("2 stems missing")) << rig.reports[0];

    rig.drop(rig.drops.getChildFile("Techno"));
    ASSERT_EQ(rig.questions.size(), 2);
    EXPECT_TRUE(rig.questions[1].contains("Add the stems to 2 sets")) << rig.questions[1];
    EXPECT_FALSE(rig.questions[1].contains("Separate")) << rig.questions[1];
    ASSERT_TRUE(rig.runEnded());
    EXPECT_EQ(rig.musicSets(), juce::StringArray({"Techno/A.a3mkv", "Techno/B.a3mkv"})) << "no second set";
    for (const auto& name : rig.musicSets())
        EXPECT_EQ(a3t::openTrack(rig.music.getChildFile(name)).layout.audioTracks, 5) << name;
    EXPECT_EQ(rig.jobsOfKind("analyze"), 0);
    rig.expectNoToken();
}

TEST(GuiDropFolder, AFailingTrackNeverStopsTheRunAndIsListedAtTheEnd)
{
    Rig rig;
    rig.open();
    rig.groove("Set/A.wav");
    rig.groove("Set/B.wav", 3.0); // the server's stems are 2 s: addStems refuses them
    rig.groove("Set/C.wav");
    rig.drop(rig.drops.getChildFile("Set"));
    ASSERT_TRUE(rig.runEnded());
    EXPECT_EQ(rig.musicSets(), juce::StringArray({"Set/A.a3mkv", "Set/B.a3mkv", "Set/C.a3mkv"}))
        << "C ran after B's stems failed; B plays as its original";
    ASSERT_EQ(rig.reports.size(), 1);
    EXPECT_TRUE(rig.reports[0].contains("3 tracks: 2 finished, 1 stems missing")) << rig.reports[0];
    EXPECT_TRUE(rig.reports[0].contains("B.wav: stems missing: ")) << rig.reports[0];
    rig.expectNoToken();
}

TEST(GuiDropFolder, TheBarSaysWhichTrackOfHowManyAndItsStage)
{
    Rig rig;
    rig.holdThePolls();
    rig.open();
    rig.groove("Two/A.wav");
    rig.groove("Two/B.wav");
    rig.drop(rig.drops.getChildFile("Two"));
    ASSERT_TRUE(uitest::pumpUntil([&] { return rig.polling.load(); }, 20000));
    uitest::pumpFor(50);
    const auto text = rig.window->originalOnlyBar().text();
    EXPECT_TRUE(text.startsWith("Separating A.wav (1 of 2): ")) << text;
    EXPECT_FALSE(text.contains("%")) << "stages only, no invented percentage: " << text;
    rig.window->separation().cancel();
    rig.release = true;
    ASSERT_TRUE(rig.runEnded(20000));
}

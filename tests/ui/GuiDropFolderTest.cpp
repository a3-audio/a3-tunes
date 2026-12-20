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

const char* analysisJson = R"({"schema": 1, "analyzer": {"name": "a3-analyze", "version": "1"},
  "tempo": {"bpm": 120.0, "confidence": 0.9}, "beats": [0.0, 0.5, 1.0, 1.5], "downbeats": [0.0],
  "events": [{"kind": "drop", "start": 0.0, "end": 2.0, "start_bar": 0, "end_bar": 1, "confidence": 0.95}],
  "cues": []})";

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
        sim->apiMinor = 1;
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

    // Separation and analyze jobs the server was asked to make, by kind.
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
        EXPECT_TRUE(Rig::analysed(set)) << name << ": the ANALYZE chain ran on it";
        const auto opened = a3t::openTrack(set);
        EXPECT_EQ(opened.layout.audioTracks, 5) << name << ": the original is in the set";
    }
    EXPECT_EQ(rig.jobsOfKind("separate"), 2);
    EXPECT_EQ(rig.jobsOfKind("analyze"), 2);
    EXPECT_EQ(rig.collisionAsked, 0) << "no further questions during the run";
    // The rig has no Discogs token: the end report lists the sets the chain's enrich step could not enrich, and
    // nothing else.
    juce::StringArray reported;
    reported.addLines(rig.reports.joinIntoString("\n"));
    for (const auto& line : reported)
        EXPECT_TRUE(line.isEmpty() || line == "Separation and analysis finished" || line.startsWith("2 tracks: ")
                    || line.contains(".wav: not enriched: no Discogs token"))
            << line;
    EXPECT_TRUE(rig.reports.joinIntoString("\n").contains("A.wav: not enriched: no Discogs token"))
        << rig.reports.joinIntoString("\n");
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

TEST(GuiDropFolder, AFailedAnalysisKeepsTheSetAndTheNextDropOnlyAnalysesIt)
{
    Rig rig;
    rig.sim->apiMinor = 0; // a server that cannot analyse yet
    rig.open();
    rig.groove("Techno/A.wav");
    rig.groove("Techno/B.wav");
    rig.drop(rig.drops.getChildFile("Techno"));
    ASSERT_TRUE(rig.runEnded());
    EXPECT_EQ(rig.musicSets(), juce::StringArray({"Techno/A.a3mkv", "Techno/B.a3mkv"})) << "the paid sets stay";
    ASSERT_EQ(rig.reports.size(), 1) << "the failures, once, at the end";
    EXPECT_TRUE(rig.reports[0].contains("A.wav: not analysed: ")) << rig.reports[0];
    EXPECT_TRUE(rig.reports[0].contains("2 not analysed")) << rig.reports[0];

    rig.sim->apiMinor = 1;
    rig.drop(rig.drops.getChildFile("Techno"));
    ASSERT_EQ(rig.questions.size(), 2);
    EXPECT_TRUE(rig.questions[1].contains("Analyse 2 sets")) << rig.questions[1];
    EXPECT_FALSE(rig.questions[1].contains("Separate")) << "nothing is separated again: " << rig.questions[1];
    ASSERT_TRUE(rig.runEnded());
    EXPECT_EQ(rig.jobsOfKind("separate"), 2) << "paid once";
    EXPECT_EQ(rig.jobsOfKind("analyze"), 2);
    EXPECT_TRUE(Rig::analysed(rig.music.getChildFile("Techno/A.a3mkv")));
    EXPECT_TRUE(Rig::analysed(rig.music.getChildFile("Techno/B.a3mkv")));
    rig.expectNoToken();
}

TEST(GuiDropFolder, AFailingTrackNeverStopsTheRunAndIsListedAtTheEnd)
{
    Rig rig;
    rig.open();
    rig.groove("Set/A.wav");
    rig.groove("Set/B.wav", 3.0); // the server's stems are 2 s: the writer refuses them
    rig.groove("Set/C.wav");
    rig.drop(rig.drops.getChildFile("Set"));
    ASSERT_TRUE(rig.runEnded());
    EXPECT_EQ(rig.musicSets(), juce::StringArray({"Set/A.a3mkv", "Set/C.a3mkv"})) << "C ran after B failed";
    ASSERT_EQ(rig.reports.size(), 1);
    EXPECT_TRUE(rig.reports[0].contains("3 tracks: 2 finished, 1 failed")) << rig.reports[0];
    EXPECT_TRUE(rig.reports[0].contains("B.wav: ")) << rig.reports[0];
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

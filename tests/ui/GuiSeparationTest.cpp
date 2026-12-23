// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
// "Separate stems..." in the window: a dropped original separated by prepare against the simulated
// server, into the first library folder, opened when done. The notice, the name collision, the
// queue of several dropped files, cancel, failures in plain words, a window closed mid-job.
#include "ui/EditorSession.h"
#include "ui/LibraryList.h"
#include "ui/MainWindow.h"
#include "ui/DeckEngine.h"
#include "ui/ShiftKey.h"
#include "ui/OriginalOnlyBar.h"
#include "ui/SeparationQueue.h"
#include "ui/Settings.h"
#include "MessagePump.h"
#include "SeparationTestKit.h"
#include "TinyA3mkv.h"

#include <SeparationServer.h>
#include <SeparationToken.h>

#include <gtest/gtest.h>

#include <atomic>
#include <sys/stat.h>

namespace
{
const juce::String serverToken = "sep-GuiSeparationToken-8d21c";
constexpr double grooveSeconds = 2.0; // as long as the simulated server's stems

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
    juce::StringPairArray environment;
    std::unique_ptr<SimSeparationService> sim =
        std::make_unique<SimSeparationService>(serverToken.toStdString(), separationkit::stems(), 1 << 20);
    separationkit::FakeClock clock;
    std::unique_ptr<MainWindow> window;
    juce::StringArray statusLog;
    int noticeAsked = 0, collisionAsked = 0, queueAsked = 0;
    bool noticeAnswer = true, queueAnswer = true;
    std::optional<PlaceChoice> collisionAnswer = PlaceChoice::keepBoth;
    juce::String lastNotice, lastCollision, lastQueueQuestion;

    Rig()
    {
        home.createDirectory();
        music.createDirectory();
        drops.createDirectory();
        work.createDirectory();
        juce::String stored, problem;
        EXPECT_TRUE(saveSeparationEndpoint(home, "https://sep.example.org", stored, problem)) << problem;
        EXPECT_TRUE(saveSeparationToken(home, {serverToken}, problem)) << problem;
    }

    ~Rig()
    {
        release = true; // a held poll lets its job finish the stop before the server goes
        window.reset();
        uitest::pumpFor(20);
    }

    MainWindow& open()
    {
        SettingsPlace place;
        place.folder = settingsFolderIn(home);
        place.token.home = home;
        place.token.environment = environment;
        place.token.makeClient = [this](const ServiceEndpoint& endpoint) -> std::unique_ptr<SeparationClient> {
            return std::make_unique<separationkit::SimClient>(*sim, endpoint, clock.timing(0));
        };
        place.workRoot = work;
        window = std::make_unique<MainWindow>(music, index, place);
        window->onStatus = [this](const juce::String& text) { statusLog.add(text); };
        window->askNotice = [this](const juce::String& text, std::function<void(bool)> reply) {
            ++noticeAsked;
            lastNotice = text;
            reply(noticeAnswer);
        };
        window->askCollision = [this](const juce::String& name, std::function<void(std::optional<PlaceChoice>)> reply) {
            ++collisionAsked;
            lastCollision = name;
            reply(collisionAnswer);
        };
        window->askToQueue = [this](const juce::String& question, std::function<void(bool)> reply) {
            ++queueAsked;
            lastQueueQuestion = question;
            reply(queueAnswer);
        };
        EXPECT_TRUE(uitest::pumpUntil([&] { return !window->scanning(); }, 10000));
        return *window;
    }

    juce::File groove(const juce::String& name) const
    {
        const auto file = drops.getChildFile(name);
        EXPECT_TRUE(testaudio::writeGrooveMix(file, grooveSeconds, {44100.0, 2, 24, false})) << name;
        return file;
    }

    bool drop(std::initializer_list<juce::File> files)
    {
        juce::StringArray paths;
        for (const auto& file : files)
            paths.add(file.getFullPathName());
        auto* target = dropTargetAbove(window->library());
        if (target == nullptr || !target->isInterestedInFileDrag(paths))
            return false;
        target->fileDragEnter(paths, 10, 10);
        target->filesDropped(paths, 12, 12);
        return true;
    }

    bool shows(const juce::File& file, int timeoutMs = 10000)
    {
        return uitest::pumpUntil(
            [&] {
                const auto track = window->session().track();
                return track != nullptr && track->file == file && !window->session().loading();
            },
            timeoutMs);
    }

    OriginalOnlyBar& bar() { return window->originalOnlyBar(); }

    bool jobEnded(int timeoutMs = 60000)
    {
        return uitest::pumpUntil([&] { return !window->separation().busy(); }, timeoutMs);
    }

    // What is in the library folder, without a set's companions: the rig's sidecars of its 3D events and
    // analysis, and a "<set>.lock" an older writer left (companionsOf names them).
    juce::StringArray musicNames() const
    {
        juce::StringArray names;
        for (const auto& f : music.findChildFiles(juce::File::findFilesAndDirectories, true, "*",
                                                  juce::File::FollowSymlinks::no))
            if (!isCompanion(f))
                names.add(f.getRelativePathFrom(music));
        names.sort(false);
        return names;
    }

    static bool isCompanion(const juce::File& f)
    {
        const auto name = f.getFileName();
        return name.endsWith(".a3mkv.lock") || name.endsWith(".a3events.json") || name.endsWith(".a3analysis.json");
    }

    juce::StringArray companionsOf(const juce::String& base) const
    {
        juce::StringArray names;
        for (const auto& f : music.findChildFiles(juce::File::findFiles, false, base + ".*"))
            if (isCompanion(f))
                names.add(f.getFileName());
        names.sort(false);
        return names;
    }

    // The server's status polls wait until `release`: the job stays running (the client's fake
    // clock would otherwise reach its 45-minute give-up within milliseconds).
    // Members, not the test's locals: a stopped job's thread may still ask the server after the test.
    std::atomic<bool> polling{false}, release{false};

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

    Settings savedSettings() const { return loadSettings(settingsFileIn(settingsFolderIn(home))).settings; }

    // Every text the window showed: the bar, its hint, the status line, everything it logged.
    void expectNoToken(const juce::String& also = {})
    {
        juce::StringArray texts(statusLog);
        texts.add(bar().text());
        texts.add(bar().separateHint());
        texts.add(window->status());
        for (const auto& text : texts)
        {
            EXPECT_FALSE(text.contains(serverToken)) << text;
            if (also.isNotEmpty())
                EXPECT_FALSE(text.contains(also)) << text;
        }
    }
};
} // namespace

TEST(GuiSeparation, TheKeyIsLiveForASeparableOriginalAndShowsTheCost)
{
    Rig rig;
    rig.open();
    const auto song = rig.groove("Song.wav");
    ASSERT_TRUE(rig.drop({song}));
    ASSERT_TRUE(rig.shows(song));
    ASSERT_TRUE(rig.bar().isVisible());
    EXPECT_EQ(rig.bar().mode(), OriginalOnlyBar::Mode::ready);
    EXPECT_TRUE(rig.bar().separateEnabled());
    EXPECT_TRUE(rig.bar().separateHint().contains("GPU s")) << "the cost is shown: " << rig.bar().separateHint();
    EXPECT_TRUE(rig.bar().separateHint().contains("estimate")) << rig.bar().separateHint();
    EXPECT_TRUE(rig.bar().text().contains("music")) << "names the first library folder: " << rig.bar().text();
}

TEST(GuiSeparation, ASeparationEndsInTheFirstLibraryFolderAndOpens)
{
    Rig rig;
    rig.open();
    const auto song = rig.groove("Song.wav");
    ASSERT_TRUE(rig.drop({song}));
    ASSERT_TRUE(rig.shows(song));
    rig.bar().pressSeparate();
    EXPECT_TRUE(rig.window->separation().busy());
    EXPECT_EQ(rig.bar().mode(), OriginalOnlyBar::Mode::running);
    EXPECT_EQ(rig.bar().separateText(), "Cancel");
    ASSERT_TRUE(rig.jobEnded());

    const auto made = rig.music.getChildFile("Song.a3mkv");
    ASSERT_EQ(rig.window->separation().snapshot().state, SeparationState::done)
        << rig.window->separation().snapshot().message;
    EXPECT_TRUE(made.existsAsFile());
    ASSERT_TRUE(rig.shows(made)) << rig.window->status();
    EXPECT_TRUE(rig.window->session().track()->hasStems());
    EXPECT_FALSE(rig.bar().isVisible()) << "a track with stems has no bar";
    EXPECT_TRUE(uitest::pumpUntil([&] { return rig.window->library().rowCount() == 1; }, 10000))
        << "the library index has it";
    EXPECT_EQ(rig.musicNames(), juce::StringArray({"Song.a3mkv"})) << "nothing else lands in the folder";
    EXPECT_TRUE(rig.companionsOf("Song").isEmpty())
        << "nothing beside it, not even a lock: the 3D events and the levels are in the file itself, the lock in the "
           "cache: " << rig.companionsOf("Song").joinIntoString(", ");
    EXPECT_TRUE(rig.work.findChildFiles(juce::File::findFilesAndDirectories, true, "*").isEmpty());
    EXPECT_EQ(rig.sim->jobsCreated(), 1);
    rig.expectNoToken();
}

// Load Lock: the original that plays stays on its deck, its separated set waits in the library.
TEST(GuiSeparation, ASeparationOfAPlayingTrackStaysInTheLibrary)
{
    Rig rig;
    rig.open();
    const auto song = rig.groove("Song.wav");
    ASSERT_TRUE(rig.drop({song}));
    ASSERT_TRUE(rig.shows(song));
    rig.bar().pressSeparate();
    auto& player = rig.window->session().transport().deck().player();
    player.play();
    ASSERT_TRUE(player.isPlaying());
    rig.window->shiftKey().state().toggle(); // SHIFT is for the next press, not for a job that ends
    ASSERT_TRUE(rig.jobEnded());
    ASSERT_TRUE(uitest::pumpUntil([&] { return rig.window->library().rowCount() == 1; }, 10000));
    EXPECT_EQ(rig.window->session().track()->file, song);
    EXPECT_TRUE(player.isPlaying());
    EXPECT_TRUE(rig.window->shiftKey().state().latched());
    EXPECT_TRUE(rig.statusLog.joinIntoString("|").contains("Song.a3mkv is in the library; deck A plays on"))
        << rig.statusLog.joinIntoString("|");
    player.pause();
}

TEST(GuiSeparation, TheNoticeComesBeforeTheFirstJobOnlyAndIsRemembered)
{
    Rig rig;
    rig.open();
    const auto song = rig.groove("Song.wav");
    ASSERT_TRUE(rig.drop({song}));
    ASSERT_TRUE(rig.shows(song));

    rig.noticeAnswer = false;
    rig.bar().pressSeparate();
    EXPECT_EQ(rig.noticeAsked, 1);
    EXPECT_TRUE(rig.lastNotice.contains("Estimate only")) << rig.lastNotice;
    EXPECT_FALSE(rig.window->separation().busy()) << "no job without the notice acknowledged";
    EXPECT_TRUE(rig.sim->requests().empty());
    EXPECT_FALSE(rig.savedSettings().separationNoticeSeen);

    rig.noticeAnswer = true;
    rig.bar().pressSeparate();
    EXPECT_EQ(rig.noticeAsked, 2);
    EXPECT_TRUE(rig.window->separation().busy());
    EXPECT_TRUE(rig.savedSettings().separationNoticeSeen) << "the flag persists";
    ASSERT_TRUE(rig.jobEnded());

    const auto next = rig.groove("Next.wav");
    ASSERT_TRUE(rig.drop({next}));
    ASSERT_TRUE(rig.shows(next));
    rig.bar().pressSeparate();
    EXPECT_EQ(rig.noticeAsked, 2) << "once acknowledged, never again";
    ASSERT_TRUE(rig.jobEnded());
}

TEST(GuiSeparation, ANameCollisionAsksAndCancelStartsNothing)
{
    Rig rig;
    rig.music.getChildFile("Song.a3mkv").replaceWithText("the old one, not a real track");
    rig.open();
    const auto song = rig.groove("Song.wav");
    ASSERT_TRUE(rig.drop({song}));
    ASSERT_TRUE(rig.shows(song));

    rig.collisionAnswer = std::nullopt;
    rig.bar().pressSeparate();
    EXPECT_EQ(rig.collisionAsked, 1);
    EXPECT_EQ(rig.lastCollision, "Song.a3mkv");
    EXPECT_FALSE(rig.window->separation().busy());
    EXPECT_TRUE(rig.sim->requests().empty());

    rig.collisionAnswer = PlaceChoice::keepBoth;
    rig.bar().pressSeparate();
    EXPECT_EQ(rig.collisionAsked, 2);
    ASSERT_TRUE(rig.jobEnded());
    EXPECT_EQ(rig.music.getChildFile("Song.a3mkv").loadFileAsString(), "the old one, not a real track");
    EXPECT_TRUE(rig.shows(rig.music.getChildFile("Song (2).a3mkv"))) << rig.window->status();
}

TEST(GuiSeparation, ReplaceTakesTheOldName)
{
    Rig rig;
    rig.music.getChildFile("Song.a3mkv").replaceWithText("the old one, not a real track");
    rig.open();
    const auto song = rig.groove("Song.wav");
    ASSERT_TRUE(rig.drop({song}));
    ASSERT_TRUE(rig.shows(song));
    rig.collisionAnswer = PlaceChoice::replace;
    rig.bar().pressSeparate();
    ASSERT_TRUE(rig.jobEnded());
    EXPECT_EQ(rig.musicNames(), juce::StringArray({"Song.a3mkv"}));
    EXPECT_TRUE(rig.shows(rig.music.getChildFile("Song.a3mkv")));
    EXPECT_TRUE(rig.window->session().track()->hasStems());
}

TEST(GuiSeparation, ARejectedTokenIsSaidPlainlyNeverShownAndLeavesNothing)
{
    Rig rig;
    const juce::String wrong = "sep-NotTheRightToken-0042";
    rig.environment.set(separationTokenEnvironmentKey, wrong);
    rig.open();
    const auto song = rig.groove("Song.wav");
    ASSERT_TRUE(rig.drop({song}));
    ASSERT_TRUE(rig.shows(song));
    rig.bar().pressSeparate();
    ASSERT_TRUE(rig.jobEnded());
    EXPECT_EQ(rig.window->separation().snapshot().state, SeparationState::failed);
    EXPECT_EQ(rig.bar().mode(), OriginalOnlyBar::Mode::failed);
    EXPECT_TRUE(rig.bar().text().contains("rejected the token")) << rig.bar().text();
    EXPECT_TRUE(rig.bar().separateEnabled()) << "another try after fixing it";
    EXPECT_TRUE(rig.musicNames().isEmpty()) << rig.musicNames().joinIntoString(", ");
    rig.expectNoToken(wrong);
}

TEST(GuiSeparation, NoServerSetIsRefusedBeforeAnyJobInTheRulesWords)
{
    Rig rig;
    const auto endpointFile = separationEndpointFile(rig.home);
    ASSERT_TRUE(endpointFile.replaceWithText("http://8.8.8.8:8000\n"));
    ASSERT_EQ(::chmod(endpointFile.getFullPathName().toRawUTF8(), 0600), 0);
    rig.open();
    const auto song = rig.groove("Song.wav");
    ASSERT_TRUE(rig.drop({song}));
    ASSERT_TRUE(rig.shows(song));
    rig.bar().pressSeparate();
    EXPECT_FALSE(rig.window->separation().busy());
    EXPECT_EQ(rig.noticeAsked, 0) << "nothing to acknowledge before the server is usable";
    EXPECT_EQ(rig.bar().mode(), OriginalOnlyBar::Mode::failed);
    EXPECT_TRUE(rig.bar().text().contains("unencrypted")) << rig.bar().text();
    EXPECT_TRUE(rig.sim->requests().empty());
}

TEST(GuiSeparation, CancelDeletesTheServersJobAndLeavesNothing)
{
    Rig rig;
    rig.holdThePolls();
    auto& polling = rig.polling;
    auto& release = rig.release;
    rig.open();
    const auto song = rig.groove("Song.wav");
    ASSERT_TRUE(rig.drop({song}));
    ASSERT_TRUE(rig.shows(song));
    rig.bar().pressSeparate();
    ASSERT_TRUE(uitest::pumpUntil([&] { return polling.load(); }, 20000));
    ASSERT_EQ(rig.bar().separateText(), "Cancel");
    EXPECT_EQ(rig.bar().mode(), OriginalOnlyBar::Mode::running);
    EXPECT_TRUE(rig.bar().text().startsWith("Separating Song.wav: ")) << rig.bar().text();
    rig.bar().pressSeparate();
    release = true;
    ASSERT_TRUE(rig.jobEnded(20000));
    EXPECT_EQ(rig.window->separation().snapshot().state, SeparationState::cancelled);
    EXPECT_EQ(rig.sim->deletedJobs().size(), 1u) << "the server's job is deleted";
    EXPECT_TRUE(rig.bar().text().startsWith("Cancelled")) << rig.bar().text();
    EXPECT_TRUE(rig.musicNames().isEmpty());
    EXPECT_TRUE(rig.work.findChildFiles(juce::File::findFilesAndDirectories, true, "*").isEmpty());
}

TEST(GuiSeparation, SeveralDroppedFilesAskOnceAndRunOneAfterAnother)
{
    Rig rig;
    rig.open();
    const auto a = rig.groove("A.wav");
    const auto b = rig.groove("B.wav");
    const auto c = rig.groove("C.flac.wav");
    std::atomic<int> active{0}, most{0};
    rig.sim->before = [&](const SimRequest& request, int) -> std::optional<SimResponse> {
        if (request.method == "POST" && request.path == "/v1/jobs")
            most = std::max(most.load(), ++active);
        if (request.method == "DELETE")
            --active;
        return std::nullopt;
    };
    ASSERT_TRUE(rig.drop({a, b, c}));
    ASSERT_TRUE(rig.shows(a));
    EXPECT_EQ(rig.queueAsked, 1) << "asked once for the lot";
    EXPECT_TRUE(rig.lastQueueQuestion.contains("3")) << rig.lastQueueQuestion;
    EXPECT_TRUE(rig.window->separation().busy());
    EXPECT_EQ(rig.noticeAsked, 0) << "the notice rides on the one question";
    EXPECT_TRUE(rig.lastQueueQuestion.contains("Estimate only")) << rig.lastQueueQuestion;
    EXPECT_EQ(rig.collisionAsked, 0);
    ASSERT_TRUE(uitest::pumpUntil([&] { return rig.musicNames().size() == 3 && !rig.window->separation().busy(); },
                                  120000))
        << rig.musicNames().joinIntoString(", ");
    EXPECT_EQ(rig.musicNames(), juce::StringArray({"A.a3mkv", "B.a3mkv", "C.flac.a3mkv"}));
    EXPECT_EQ(most.load(), 1) << "one job at a time";
    EXPECT_TRUE(rig.shows(rig.music.getChildFile("A.a3mkv"))) << "the shown original's file opens";
}

TEST(GuiSeparation, SeveralDroppedFilesDeclinedOpenTheFirstOnly)
{
    Rig rig;
    rig.open();
    const auto a = rig.groove("A.wav");
    const auto b = rig.groove("B.wav");
    rig.queueAnswer = false;
    ASSERT_TRUE(rig.drop({a, b}));
    ASSERT_TRUE(rig.shows(a));
    EXPECT_EQ(rig.queueAsked, 1);
    EXPECT_FALSE(rig.window->separation().busy());
    EXPECT_TRUE(rig.sim->requests().empty());
}

TEST(GuiSeparation, ClosingTheWindowWhileAJobRunsIsSafe)
{
    Rig rig;
    rig.holdThePolls();
    auto& polling = rig.polling;
    auto& release = rig.release;
    rig.open();
    const auto song = rig.groove("Song.wav");
    ASSERT_TRUE(rig.drop({song}));
    ASSERT_TRUE(rig.shows(song));
    rig.bar().pressSeparate();
    ASSERT_TRUE(uitest::pumpUntil([&] { return polling.load(); }, 20000));
    release = true;
    rig.window.reset();
    ASSERT_TRUE(uitest::pumpUntil([&] { return rig.sim->deletedJobs().size() == 1; }, 20000))
        << "the closed window's job is stopped and deleted on the server";
    uitest::pumpFor(100);
    EXPECT_TRUE(rig.musicNames().isEmpty());
}

TEST(GuiSeparation, PicturesWhenAsked)
{
    const auto folder = juce::SystemStats::getEnvironmentVariable("A3TUNES_TEST_PICTURES", {});
    if (folder.isEmpty())
        GTEST_SKIP() << "A3TUNES_TEST_PICTURES is not set";
    const auto write = [&folder](MainWindow& window, const juce::String& name) {
        auto* content = window.getContentComponent();
        const auto image = content->createComponentSnapshot(content->getLocalBounds());
        const auto out = juce::File(folder).getChildFile(name);
        out.deleteFile();
        juce::FileOutputStream stream(out);
        ASSERT_TRUE(stream.openedOk());
        EXPECT_TRUE(juce::PNGImageFormat().writeImageToStream(image, stream));
    };

    Rig rig;
    rig.holdThePolls();
    auto& polling = rig.polling;
    auto& release = rig.release;
    auto& window = rig.open();
    window.setSize(1280, 800);
    const auto song = rig.groove("Song.wav");
    ASSERT_TRUE(rig.drop({song}));
    ASSERT_TRUE(rig.shows(song));
    window.refreshTransport();
    write(window, "bar-idle.png");

    rig.bar().pressSeparate();
    ASSERT_TRUE(uitest::pumpUntil([&] { return polling.load(); }, 20000));
    uitest::pumpFor(100);
    window.refreshTransport();
    write(window, "bar-running.png");
    rig.bar().pressSeparate(); // Cancel
    release = true;
    ASSERT_TRUE(rig.jobEnded(20000));
    window.refreshTransport();
    write(window, "bar-cancelled.png");

    rig.environment.set(separationTokenEnvironmentKey, "sep-WrongOneForThePicture-1");
    rig.window.reset();
    rig.sim->before = nullptr;
    auto& again = rig.open();
    again.setSize(1280, 800);
    ASSERT_TRUE(rig.drop({song}));
    ASSERT_TRUE(rig.shows(song));
    rig.bar().pressSeparate();
    ASSERT_TRUE(rig.jobEnded());
    again.refreshTransport();
    write(again, "bar-failed.png");
}

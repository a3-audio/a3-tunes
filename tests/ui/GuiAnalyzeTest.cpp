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
#include "ui/TransportBar.h"
#include "MessagePump.h"
#include "SeparationTestKit.h"
#include "TinyA3mkv.h"

#include <AnalyzeStore.h>
#include <SeparationServer.h>
#include <SeparationToken.h>

#include <a3t/Reader.h>

#include <gtest/gtest.h>

namespace
{
const juce::String serverToken = "sep-GuiAnalyzeToken-51f0e";

const char* analysisJson = R"({"schema": 1, "analyzer": {"name": "a3-analyze", "version": "1"},
  "tempo": {"bpm": 120.0, "confidence": 0.9}, "beats": [0.5, 1.0, 1.5, 2.0], "downbeats": [0.5],
  "events": [{"kind": "drop", "start": 2.5, "end": 4.5, "start_bar": 1, "end_bar": 2, "confidence": 0.95}],
  "cues": []})";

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
        sim->apiMinor = 1;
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

// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
// A hot cue puts the playhead at the cue in every view, and the view follows it: a view scrolled away by hand
// (the wheel) is centred on the playhead again, so the playhead stands at the follow model's fixed place.
#include "ui/CuePage.h"
#include "ui/DeckEngine.h"
#include "ui/DeckHeader.h"
#include "ui/GridPage.h"
#include "ui/GridView.h"
#include "ui/HotCuePads.h"
#include "ui/HotCues.h"
#include "ui/MainWindow.h"
#include "ui/Quantize.h"
#include "ui/TabBar.h"
#include "ui/TrackPages.h"
#include "ui/WaveformStrip.h"
#include "DeckPlay.h"
#include "MessagePump.h"
#include "TinyA3mkv.h"

#include <gtest/gtest.h>

namespace
{
constexpr int blockSize = 256;
constexpr double cueAt = 20.0;

struct PlayheadCue : ::testing::Test
{
    tiny::TempDir temp;
    juce::File music = temp.dir.getChildFile("music");
    juce::File file;
    std::unique_ptr<MainWindow> window;

    PlayheadCue()
    {
        music.createDirectory();
        tiny::Spec spec;
        spec.title = "Long";
        spec.seconds = 40.0;
        a3t::Cue cue;
        cue.kind = a3t::Cue::Kind::hot;
        cue.slot = 0;
        cue.time = cueAt;
        spec.cues = {cue};
        file = tiny::write(music, "long", spec);
        window = std::make_unique<MainWindow>(music, temp.dir.getChildFile("library.json"));
        deckplay::prepare(session(), blockSize);
        window->openFileInto(0, file);
        EXPECT_TRUE(uitest::pumpUntil([&] {
            const auto track = session().trackOf(0);
            return track != nullptr && track->file == file && !session().loading() && player().isReady();
        }));
        window->quantize().setOn(false);
        window->selectDeck(0);
    }

    ~PlayheadCue() override { player().pause(); }

    EditorSession& session() { return window->session(); }
    StemDeckPlayer& player() { return session().decks().deck(0).player(); }

    static void wheelOn(juce::Component& view, float deltaY)
    {
        juce::MouseWheelDetails details{};
        details.deltaY = deltaY;
        const auto at = view.getLocalBounds().getCentre().toFloat();
        auto mouse = juce::Desktop::getInstance().getMainMouseSource();
        const juce::MouseEvent event(mouse, at, juce::ModifierKeys(), juce::MouseInputSource::defaultPressure, 0.0f, 0.0f,
                                     0.0f, 0.0f, &view, &view, juce::Time::getCurrentTime(), at, juce::Time::getCurrentTime(),
                                     0, false);
        view.mouseWheelMove(event, details);
    }

    // Every view that shows the playhead is scrolled away from it by hand, the deck standing at 5 s.
    void scrollEveryViewAway()
    {
        player().setPosition(5.0);
        window->refreshTransport();
        window->dualStrip(0).scrollBy(8.0);
        window->strip().scrollBy(8.0);
        wheelOn(window->trackPages().gridPage().view(), -1.0f);
        wheelOn(window->trackPages().cuePage().view(), -1.0f);
        ASSERT_GT(window->dualStrip(0).viewCentreSeconds(), 5.0 + 1.0) << "the setup scrolled the view";
        ASSERT_GT(window->strip().viewCentreSeconds(), 5.0 + 1.0);
        ASSERT_GT(window->trackPages().gridPage().view().viewAnchorSeconds(), 5.0 + 1.0);
        ASSERT_GT(window->trackPages().cuePage().view().viewAnchorSeconds(), 5.0 + 1.0);
    }

    void expectEveryViewAtTheCue(const char* where, double expected = cueAt)
    {
        const auto at = player().getPosition();
        EXPECT_NEAR(at, expected, 0.01) << where << ": the deck stands where it was sent";
        EXPECT_NEAR(window->dualStrip(0).playheadSeconds(), at, 1e-6) << where;
        EXPECT_NEAR(window->dualStrip(0).viewCentreSeconds(), at, 1e-6) << where << ": dual strip follows";
        EXPECT_NEAR(window->strip().playheadSeconds(), at, 1e-6) << where;
        EXPECT_NEAR(window->strip().viewCentreSeconds(), at, 1e-6) << where << ": edit strip follows";
        auto& grid = window->trackPages().gridPage().view();
        EXPECT_NEAR(grid.playheadSeconds(), at, 1e-6) << where;
        EXPECT_NEAR(grid.viewAnchorSeconds(), at, 1e-6) << where << ": GRID view follows";
        auto& cues = window->trackPages().cuePage().view();
        EXPECT_NEAR(cues.playheadSeconds(), at, 1e-6) << where;
        EXPECT_NEAR(cues.viewAnchorSeconds(), at, 1e-6) << where << ": CUE view follows";
        const auto image = window->dualStrip(0).createComponentSnapshot(window->dualStrip(0).getLocalBounds());
        EXPECT_GT(image.getWidth(), 0) << "the strip paints";
    }
};
} // namespace

TEST_F(PlayheadCue, APadFromPauseCentresEveryViewOnTheCue)
{
    for (const auto tab : {tabs::Tab::play, tabs::Tab::edit})
    {
        window->tabBar().select(tab);
        player().pause();
        scrollEveryViewAway();
        window->hotCuePads(0).pressPad(0);
        ASSERT_TRUE(player().isPlaying());
        expectEveryViewAtTheCue(tab == tabs::Tab::play ? "PLAY, from pause" : "EDIT, from pause");
    }
}

TEST_F(PlayheadCue, APadWhilePlayingCentresEveryViewOnTheCue)
{
    for (const auto tab : {tabs::Tab::play, tabs::Tab::edit})
    {
        window->tabBar().select(tab);
        scrollEveryViewAway();
        player().play();
        window->hotCuePads(0).pressPad(0);
        expectEveryViewAtTheCue(tab == tabs::Tab::play ? "PLAY, playing" : "EDIT, playing");
    }
}

TEST_F(PlayheadCue, TheHeaderCueFromPlayGoesBackAndTheViewsFollow)
{
    window->tabBar().select(tabs::Tab::play);
    scrollEveryViewAway();
    player().setCuePoint(cueAt);
    player().play();
    window->deckHeader(0).pressCue();
    EXPECT_FALSE(player().isPlaying());
    expectEveryViewAtTheCue("CUE from play");
}

TEST_F(PlayheadCue, TheWheelStillScrollsWhileTheDeckStands)
{
    window->tabBar().select(tabs::Tab::play);
    player().pause();
    scrollEveryViewAway();
    window->refreshTransport();
    EXPECT_GT(window->dualStrip(0).viewCentreSeconds(), 6.0) << "no cue was pressed: the hand's scroll stays";
}

TEST_F(PlayheadCue, ASeekFromTheDualViewCentresEveryViewOnThePlayhead)
{
    window->tabBar().select(tabs::Tab::play);
    for (const auto fromOverview : {false, true})
    {
        player().pause();
        scrollEveryViewAway();
        if (fromOverview)
            window->deckOverview(0).onSeek(12.0);
        else
            window->dualStrip(0).onSeek(12.0);
        expectEveryViewAtTheCue(fromOverview ? "overview seek" : "strip seek", 12.0);
    }
}

TEST_F(PlayheadCue, PlayFromPauseCentresEveryViewOnThePlayhead)
{
    window->tabBar().select(tabs::Tab::play);
    player().pause();
    scrollEveryViewAway();
    window->deckHeader(0).onPlay();
    ASSERT_TRUE(player().isPlaying());
    expectEveryViewAtTheCue("PLAY from pause", 5.0);
}

TEST_F(PlayheadCue, APauseKeepsTheHandsScroll)
{
    window->tabBar().select(tabs::Tab::play);
    player().play();
    window->deckHeader(0).onPlay(); // pause
    scrollEveryViewAway();
    window->refreshTransport();
    EXPECT_GT(window->dualStrip(0).viewCentreSeconds(), 6.0) << "pausing does not undo a scroll made while standing";
}

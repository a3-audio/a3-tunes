// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "ui/DeckEngine.h"
#include "ui/DeckHeader.h"
#include "ui/DeckOverview.h"
#include "ui/EditorSession.h"
#include "ui/MainWindow.h"
#include "ui/Palette.h"
#include "ui/TabBar.h"
#include "DeckPlay.h"
#include "MessagePump.h"
#include "TinyA3mkv.h"

#include <gtest/gtest.h>

#include <cmath>

// The remaining time and the end warning in the window: the player's position, tempo and loop, the settings' seconds.
namespace
{
struct EndWarningFlow : ::testing::Test
{
    tiny::TempDir temp;
    juce::File music = temp.dir.getChildFile("music");
    juce::File config = temp.dir.getChildFile("config");
    juce::File file;
    std::unique_ptr<MainWindow> window;

    EndWarningFlow()
    {
        music.createDirectory();
        tiny::Spec spec; // 120 BPM, first beat at 0.5 s
        spec.title = "Track";
        spec.seconds = 40.0;
        file = tiny::write(music, "track", spec);
        open();
    }

    ~EndWarningFlow() override
    {
        player().pause();
        window.reset();
    }

    void open()
    {
        window.reset();
        window = std::make_unique<MainWindow>(music, temp.dir.getChildFile("library.json"), SettingsPlace{config, {}, {}, {}});
        window->setSize(1366, 768);
        deckplay::prepare(session(), 256);
        window->tabBar().select(tabs::Tab::play);
        window->openFileInto(0, file);
        ASSERT_TRUE(uitest::pumpUntil([&] { return !session().loading() && session().trackOf(0) != nullptr && player().isReady(); }));
    }

    EditorSession& session() { return window->session(); }
    StemDeckPlayer& player() { return session().decks().deck(0).player(); }
    DeckHeader& header() { return window->deckHeader(0); }

    // No block is rendered: the playhead stays where it is put.
    void showAt(double seconds)
    {
        player().setPosition(seconds);
        window->refreshTransport();
    }
    bool edgeLit() { return window->deckOverview(0).endEdgeLit(); }
    juce::Colour timeColour() { return header().timeLabel().findColour(juce::Label::textColourId); }
};
} // namespace

TEST_F(EndWarningFlow, TheRemainingTimeIsLargeAndRunsOnTheClockOnTheWall)
{
    showAt(10.0);
    EXPECT_EQ(header().timeText(), "-0:30.0");
    EXPECT_EQ(header().sideTimeText(), "0:10.0");
    player().setSpeed(1.25);
    window->refreshTransport();
    EXPECT_EQ(header().timeText(), "-0:24.0");
    player().setPitchBend(1.04);
    window->refreshTransport();
    EXPECT_EQ(header().timeText(), "-0:24.0") << "a bend does not make it twitch";
}

TEST_F(EndWarningFlow, OrangeAtThirtyAndTheEdgeBlinksOnTheBeatAtTen)
{
    player().play();
    showAt(5.0);
    EXPECT_EQ(timeColour(), palette::text);
    showAt(15.0);
    EXPECT_EQ(timeColour(), palette::endWarning);
    EXPECT_FALSE(edgeLit());
    // The blink is the other deck's beat while that one plays: 120 BPM, one beat lit, the next dark.
    auto& other = session().decks().deck(1).player();
    window->openFileInto(1, file);
    ASSERT_TRUE(uitest::pumpUntil([&] { return !session().loading() && session().trackOf(1) != nullptr && other.isReady(); }));
    other.play();
    other.setPosition(2.6);
    showAt(33.0);
    const auto first = edgeLit();
    EXPECT_EQ(timeColour() == palette::endWarning, first) << "the number and the edge blink together";
    other.setPosition(3.1);
    showAt(33.0);
    EXPECT_NE(edgeLit(), first);
    EXPECT_EQ(timeColour() == palette::endWarning, !first);
    EXPECT_FALSE(window->deckOverview(1).endEdgeLit()) << "the deck with time left does not";

    player().pause();
    for (const auto at : {2.6, 3.1})
    {
        other.setPosition(at);
        showAt(33.0);
        EXPECT_FALSE(edgeLit()) << "in pause nothing blinks";
        EXPECT_EQ(timeColour(), palette::endWarning);
    }
    other.pause();
}

TEST_F(EndWarningFlow, ARunningLoopHoldsTheWarningBack)
{
    player().play();
    player().restoreLoop(32.0, 34.0);
    showAt(33.0);
    ASSERT_TRUE(player().hasLoop());
    EXPECT_EQ(timeColour(), palette::text);
    EXPECT_FALSE(edgeLit());
}

TEST_F(EndWarningFlow, ATapOnTheTimeSwapsBothDecksAndIsKept)
{
    showAt(10.0);
    header().onTimeTap();
    EXPECT_EQ(header().timeText(), "0:10.0");
    EXPECT_EQ(header().sideTimeText(), "-0:30.0");
    EXPECT_EQ(loadSettings(settingsFileIn(config)).settings.timeMode, decktime::Mode::elapsed);
    window->deckHeader(1).onTimeTap();
    EXPECT_EQ(header().timeText(), "-0:30.0") << "one choice for both decks";
    window->deckHeader(1).onTimeTap();
    open();
    showAt(10.0);
    EXPECT_EQ(header().timeText(), "0:10.0") << "at the next start too";
}

TEST_F(EndWarningFlow, TheSettingsSecondsCount)
{
    window->openSettings();
    window->settingsPanel()->chooseEndLimits({12, 0});
    player().play();
    showAt(15.0);
    EXPECT_EQ(timeColour(), palette::text) << "25 s to go";
    showAt(30.0);
    EXPECT_EQ(timeColour(), palette::endWarning);
    showAt(35.1);
    EXPECT_EQ(timeColour(), palette::endWarning);
    EXPECT_FALSE(edgeLit()) << "0: no blink";
}

// Not a check: with A3TUNES_TEST_PICTURES naming a folder, LIVE and EDIT with the two stages and the locked LOAD.
TEST_F(EndWarningFlow, PicturesWhenAsked)
{
    const auto folder = juce::SystemStats::getEnvironmentVariable("A3TUNES_TEST_PICTURES", {});
    if (folder.isEmpty())
        GTEST_SKIP() << "A3TUNES_TEST_PICTURES is not set";
    const auto save = [&](const juce::String& name, juce::Component& component) {
        const auto image = component.createComponentSnapshot(component.getLocalBounds(), false, 1.0f);
        const auto to = juce::File(folder).getChildFile(name + ".png");
        to.deleteFile();
        juce::FileOutputStream out(to);
        ASSERT_TRUE(out.openedOk());
        EXPECT_TRUE(juce::PNGImageFormat().writeImageToStream(image, out));
    };
    window->openFileInto(1, file);
    ASSERT_TRUE(uitest::pumpUntil([&] { return !session().loading() && session().trackOf(1) != nullptr; }));
    player().play();
    auto& other = session().decks().deck(1).player(); // paused, 25 s to go
    other.setPosition(15.0);
    const auto until = [&](bool lit) { // with no other deck playing the blink runs on the clock
        ASSERT_TRUE(uitest::pumpUntil([&] { showAt(32.6); return edgeLit() == lit; }));
    };
    for (const auto size : {juce::Point<int>(1366, 768), juce::Point<int>(1920, 1080)})
    {
        window->setSize(size.x, size.y);
        const auto width = "-" + juce::String(size.x);
        window->tabBar().select(tabs::Tab::play);
        until(true);
        save("live-lit" + width, *window->getContentComponent());
        until(false);
        save("live-dark" + width, *window->getContentComponent());
        window->tabBar().select(tabs::Tab::edit);
        until(true);
        save("edit" + width, *window->getContentComponent());
    }
    window->openSettings();
    window->settingsPanel()->showPage(SettingsPanel::Page::decks);
    uitest::pumpFor(200); // the tree places its rows later
    save("settings-decks", *window->settingsPanel()->getTopLevelComponent());
}

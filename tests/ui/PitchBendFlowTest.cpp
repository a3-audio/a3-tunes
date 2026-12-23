// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "ui/DeckEngine.h"
#include "ui/DeckHeader.h"
#include "ui/DeckTempoRow.h"
#include "ui/EditorSession.h"
#include "ui/MainWindow.h"
#include "ui/SettingsWindow.h"
#include "ui/TabBar.h"
#include "DeckPlay.h"
#include "MessagePump.h"
#include "TinyA3mkv.h"

#include <gtest/gtest.h>

// The bend keys in the window: the screen's, the keyboard's comma and full stop, and the size from the Settings
// (what a bend does beside SYNC is DeckSyncTest's).
namespace
{
constexpr auto down = juce::Button::buttonDown, up = juce::Button::buttonNormal;

struct PitchBendFlow : ::testing::Test
{
    tiny::TempDir temp;
    juce::File music = temp.dir.getChildFile("music");
    juce::File config = temp.dir.getChildFile("config");
    juce::File file;
    std::unique_ptr<MainWindow> window;

    PitchBendFlow()
    {
        music.createDirectory();
        tiny::Spec spec; // 120 BPM
        spec.title = "Track";
        spec.seconds = 20.0;
        file = tiny::write(music, "track", spec);
        window = std::make_unique<MainWindow>(music, temp.dir.getChildFile("library.json"), SettingsPlace{config, {}, {}, {}});
        window->setSize(1366, 768);
        deckplay::prepare(session(), 256);
        window->tabBar().select(tabs::Tab::play);
        for (const auto deck : {1, 0})
        {
            window->openFileInto(deck, file);
            uitest::pumpUntil([&] { return !session().loading() && session().trackOf(deck) != nullptr && player(deck).isReady(); });
        }
        window->refreshTransport();
    }

    ~PitchBendFlow() override
    {
        for (int d = 0; d < DeckEngine::decks; ++d)
            player(d).pause();
        window.reset();
    }

    EditorSession& session() { return window->session(); }
    StemDeckPlayer& player(int deck) { return session().decks().deck(deck).player(); }
    DeckTempoRow& row(int deck) { return window->tempoRow(deck); }
    static juce::KeyPress comma() { return juce::KeyPress(',', juce::ModifierKeys(), ','); }
    static juce::KeyPress fullStop() { return juce::KeyPress('.', juce::ModifierKeys(), '.'); }
};
} // namespace

// The deck runs faster, and nothing that is read moves: the pot, the BPM, the percentage, the remaining time.
TEST_F(PitchBendFlow, HeldItBendsItsDeckAndTheReadoutsStand)
{
    for (int deck = 0; deck < DeckEngine::decks; ++deck)
    {
        row(deck).fader().setValue(0.25, juce::sendNotificationSync); // +2 %
        window->refreshTransport();
        const auto tempo = window->deckHeader(deck).tempoText(), time = window->deckHeader(deck).timeText();
        row(deck).fasterKey().setState(down);
        EXPECT_DOUBLE_EQ(player(deck).getEffectiveRate(), 1.02 * 1.04);
        EXPECT_EQ(player(1 - deck).getPitchBend(), 1.0) << "only its own deck";
        window->refreshTransport();
        EXPECT_EQ(window->deckHeader(deck).tempoText(), tempo);
        EXPECT_EQ(window->deckHeader(deck).timeText(), time);
        EXPECT_DOUBLE_EQ(row(deck).fader().getValue(), 0.25);
        row(deck).fasterKey().setState(up);
        EXPECT_EQ(player(deck).getEffectiveRate(), 1.02);
        row(deck).slowerKey().setState(down);
        EXPECT_DOUBLE_EQ(player(deck).getPitchBend(), 0.96);
        row(deck).slowerKey().setState(up);
        EXPECT_EQ(player(deck).getPitchBend(), 1.0);
    }
}

TEST_F(PitchBendFlow, CommaAndFullStopBendTheDeckSelectedAtThePress)
{
    window->selectDeck(1);
    EXPECT_TRUE(window->keyPressedInContent(comma()));
    EXPECT_TRUE(window->keyPressedInContent(comma())) << "the keyboard's repeat is taken";
    EXPECT_DOUBLE_EQ(player(1).getPitchBend(), 0.96);
    EXPECT_EQ(player(0).getPitchBend(), 1.0);
    window->selectDeck(0);
    EXPECT_TRUE(window->keyPressedInContent(comma()));
    EXPECT_EQ(player(0).getPitchBend(), 1.0) << "still the first press";
    EXPECT_TRUE(window->keyPressedInContent(fullStop()));
    EXPECT_DOUBLE_EQ(player(0).getPitchBend(), 1.04);
    window->keysReleasedInContent();
    for (int d = 0; d < DeckEngine::decks; ++d)
        EXPECT_EQ(player(d).getPitchBend(), 1.0) << d;
}

TEST_F(PitchBendFlow, TheKeyboardLostAndAPageChangeAreReleases)
{
    window->selectDeck(0);
    window->keyPressedInContent(fullStop());
    row(1).slowerKey().setState(down);
    ASSERT_DOUBLE_EQ(player(0).getPitchBend(), 1.04);
    ASSERT_DOUBLE_EQ(player(1).getPitchBend(), 0.96);
    ASSERT_FALSE(window->isActiveWindow());
    window->activeWindowStatusChanged();
    for (int d = 0; d < DeckEngine::decks; ++d)
        EXPECT_EQ(player(d).getPitchBend(), 1.0) << d;
    row(1).slowerKey().setState(up);

    row(1).slowerKey().setState(down);
    ASSERT_DOUBLE_EQ(player(1).getPitchBend(), 0.96);
    window->tabBar().select(tabs::Tab::edit);
    EXPECT_EQ(player(1).getPitchBend(), 1.0) << "no release would come from a key no longer shown";
}

// SYNC pressed while + is held: the bend ends, the keys go grey, the release does nothing.
TEST_F(PitchBendFlow, SyncGreysTheHeldKeyAndTakesOver)
{
    row(1).fasterKey().setState(down);
    ASSERT_DOUBLE_EQ(player(1).getPitchBend(), 1.04);
    row(1).onSync();
    EXPECT_EQ(player(1).getPitchBend(), 1.0);
    EXPECT_FALSE(row(1).fasterKey().isEnabled());
    EXPECT_FALSE(row(1).fader().isEnabled());
    EXPECT_TRUE(row(0).fasterKey().isEnabled()) << "the leader can bend";
    window->selectDeck(1);
    window->keyPressedInContent(fullStop());
    EXPECT_EQ(player(1).getPitchBend(), 1.0) << "the keyboard neither";
    window->keysReleasedInContent();
    row(1).onSync();
    EXPECT_TRUE(row(1).fasterKey().isEnabled());
}

TEST_F(PitchBendFlow, TheSizeIsTheSettings)
{
    window->openSettings();
    auto& bends = window->settingsPanel()->decksPage();
    ASSERT_TRUE(bends.bendKey(0).onClick != nullptr);
    bends.bendKey(0).onClick();
    row(0).fasterKey().setState(down);
    EXPECT_DOUBLE_EQ(player(0).getPitchBend(), 1.02);
    row(0).fasterKey().setState(up);
}

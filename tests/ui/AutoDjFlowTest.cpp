// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "ui/DeckEngine.h"
#include "ui/DeckHeader.h"
#include "ui/DeckSync.h"
#include "ui/EditorSession.h"
#include "ui/LibraryList.h"
#include "ui/MainWindow.h"
#include "ui/MixerPanel.h"
#include "DeckPlay.h"
#include "MessagePump.h"
#include "TinyA3mkv.h"

#include <EventDocument.h>

#include <gtest/gtest.h>

// The Auto-DJ in the window: real decks playing short sets from the library, blocks rendered as a device asks for
// them. What it decides is TunesAutoDjTest's; here is that the window carries it out.
namespace
{
constexpr int blockSize = 256;

struct AutoDjFlow : ::testing::Test
{
    tiny::TempDir temp;
    juce::File music = temp.dir.getChildFile("music");
    std::array<juce::File, 4> songs;
    std::unique_ptr<MainWindow> window;

    AutoDjFlow()
    {
        music.createDirectory();
        const char* const titles[] = {"One", "Two", "Three", "Vier"};
        for (size_t s = 0; s < songs.size(); ++s)
        {
            tiny::Spec spec;
            spec.title = titles[s];
            spec.seconds = 12.0;
            songs[s] = tiny::write(music, juce::String((int)s + 1) + " " + titles[s], spec);
        }
        window = std::make_unique<MainWindow>(music, temp.dir.getChildFile("library.json"),
                                              SettingsPlace{temp.dir.getChildFile("config"), {}, {}, {}});
        deckplay::prepare(session(), blockSize);
        window->askAboutUnsaved = [](std::function<void(MainWindow::UnsavedChoice)>) {
            ADD_FAILURE() << "the Auto-DJ asks nothing";
        };
        EXPECT_TRUE(uitest::pumpUntil([&] { return !window->scanning() && library().rowCount() == 4; }, 10000));
    }

    ~AutoDjFlow() override
    {
        for (int d = 0; d < DeckEngine::decks; ++d)
            player(d).pause();
        window.reset();
    }

    EditorSession& session() { return window->session(); }
    StemDeckPlayer& player(int deck) { return session().decks().deck(deck).player(); }
    LibraryList& library() { return window->library(); }
    Mixer& desk() { return session().decks().mixer(); }

    bool holds(int deck, int song)
    {
        const auto track = session().trackOf(deck);
        return track != nullptr && track->file == songs[(size_t)song];
    }

    // Blocks as fast as they render (faster than a device), the window's timers between them.
    bool playUntil(const std::function<bool()>& done, int timeoutMs = 20000)
    {
        juce::AudioBuffer<float> buffer(2, blockSize);
        return uitest::pumpUntil(
            [&] {
                for (int b = 0; b < 2; ++b)
                    session().decks().getNextAudioBlock(juce::AudioSourceChannelInfo(buffer));
                return done();
            },
            timeoutMs);
    }

    void openByHand(int deck, int song)
    {
        window->openFileInto(deck, songs[(size_t)song]);
        ASSERT_TRUE(uitest::pumpUntil([&] { return !session().loading() && holds(deck, song) && player(deck).isReady(); }));
    }

    // Deck A plays song 1, AUTO-DJ on.
    void startOnA()
    {
        openByHand(0, 0);
        player(0).play();
        library().autoDjKey().onClick();
        window->refreshTransport();
        ASSERT_TRUE(library().autoDjKey().getToggleState());
    }
    bool bothPlay() { return player(0).isPlaying() && player(1).isPlaying(); }
};
} // namespace

TEST_F(AutoDjFlow, ItStartsOffAndPlaysTheSelectedRowWhenNothingPlays)
{
    EXPECT_FALSE(library().autoDjKey().getToggleState());
    EXPECT_EQ(library().autoDjModeKey().getButtonText(), "REPEAT ALL");
    library().selectRow(2);
    library().autoDjKey().onClick();
    ASSERT_TRUE(playUntil([&] { return player(0).isPlaying(); }));
    EXPECT_TRUE(holds(0, 2));
    window->refreshTransport();
    EXPECT_TRUE(library().isNextRow(3));
    EXPECT_EQ(library().hintText(), "Next: Fixture - Vier");
}

TEST_F(AutoDjFlow, ItMixesTheNextRowInWithoutMovingTheDjsDeckOrSelection)
{
    startOnA();
    library().selectRow(1);
    window->mixerPanel().slider(MixerPanel::Control::volume, 1).setValue(0.2, juce::sendNotificationSync);
    desk().stemMute(0, 3).store(true); // the DJ's own
    ASSERT_TRUE(playUntil([&] { return bothPlay(); }));
    EXPECT_TRUE(holds(1, 1));
    EXPECT_EQ(session().transport().selected(), 0) << "the DJ's deck stays the shown one";
    EXPECT_EQ(library().selectedRow(), 1);
    EXPECT_FLOAT_EQ(desk().channel(1).volume.load(), 1.0f) << "its fader at unity";
    EXPECT_TRUE(window->deckSync().synced(1));
    EXPECT_TRUE(player(1).isStemMuted(3)) << "held back";
    EXPECT_FALSE(desk().stemMute(1, 3).load()) << "by the gate, not by the DJ's key";
    window->refreshTransport();
    EXPECT_TRUE(library().autoDjKey().getButtonText().startsWith("MIX"));
    ASSERT_TRUE(playUntil([&] { return !player(0).isPlaying() && !player(1).isStemMuted(3); }));
    EXPECT_TRUE(player(1).isPlaying());
    EXPECT_FALSE(window->deckSync().synced(1));
    EXPECT_TRUE(desk().stemMute(0, 3).load()) << "the DJ's mute as it was";

    window->selectDeck(1); // its editor was made while it was not shown
    ASSERT_NE(window->document(), nullptr);
    EXPECT_FALSE(window->hasUnsavedEdits());
    ASSERT_TRUE(playUntil([&] { return holds(0, 2) && player(0).isPlaying(); })) << "and on, back on deck A";
}

TEST_F(AutoDjFlow, TheListIsTheOneShown)
{
    startOnA();
    library().setSearchText("vier");
    ASSERT_TRUE(playUntil([&] { return bothPlay(); }));
    EXPECT_TRUE(holds(1, 3));
}

TEST_F(AutoDjFlow, UnsavedEditsOnTheOtherDeckAreWaitedForAndSaid)
{
    openByHand(1, 3);
    auto* document = window->document();
    ASSERT_NE(document, nullptr);
    ASSERT_TRUE(document->insertEvent(tiny::shot(0, 2.0)).ok());
    ASSERT_TRUE(document->dirty());
    startOnA();
    const juce::String waits = "Auto-DJ waits for deck B: unsaved edits";
    ASSERT_TRUE(playUntil([&] { return library().hintText() == waits; }));
    EXPECT_TRUE(window->status().contains(waits)) << window->status();
    playUntil([] { return false; }, 1500);
    EXPECT_TRUE(holds(1, 3)) << "the edited track is still there";
    EXPECT_FALSE(player(1).isPlaying());
}

TEST_F(AutoDjFlow, ASetTheDeckRefusesIsSkipped)
{
    songs[1].replaceWithText("no set any more");
    startOnA();
    juce::StringArray said;
    window->onStatus = [&said](const juce::String& text) { said.add(text); };
    ASSERT_TRUE(playUntil([&] { return holds(1, 2); }));
    EXPECT_TRUE(said.joinIntoString("\n").contains("Auto-DJ skipped 2 Two")) << said.joinIntoString("\n");
    ASSERT_TRUE(playUntil([&] { return player(1).isPlaying(); }));
}

TEST_F(AutoDjFlow, PauseHoldsItAndPlayGoesOn)
{
    startOnA();
    ASSERT_TRUE(playUntil([&] { return player(0).getPosition() > 0.5; }));
    window->deckHeader(0).onPlay();
    ASSERT_FALSE(player(0).isPlaying());
    playUntil([] { return false; }, 1500);
    EXPECT_FALSE(player(1).isPlaying());
    EXPECT_EQ(library().hintText(), "Auto-DJ holds: deck A is paused");
    window->deckHeader(0).onPlay();
    ASSERT_TRUE(playUntil([&] { return bothPlay(); }));
}

TEST_F(AutoDjFlow, SwitchedOffInAMixTheKeysShowWhatIsSilent)
{
    startOnA();
    ASSERT_TRUE(playUntil([&] { return bothPlay(); }));
    library().autoDjKey().onClick();
    EXPECT_FALSE(library().autoDjKey().getToggleState());
    EXPECT_TRUE(desk().stemMute(1, 3).load());
    for (int d = 0; d < DeckEngine::decks; ++d)
        for (int s = 0; s < Mixer::stems; ++s)
            EXPECT_FALSE(desk().stemHeldBack(d, s).load());
    EXPECT_FALSE(library().hintText().startsWith("Next"));
}

TEST_F(AutoDjFlow, TheModeKeyGoesRound)
{
    auto& key = library().autoDjModeKey();
    key.onClick();
    EXPECT_EQ(key.getButtonText(), "REPEAT ONE");
    key.onClick();
    EXPECT_EQ(key.getButtonText(), "SHUFFLE");
    key.onClick();
    EXPECT_EQ(key.getButtonText(), "REPEAT ALL");
}

// The DJ listens into the waiting deck with CUE held: it plays, but it is no start of theirs. The mix comes at its own
// time, and then the deck is the Auto-DJ's: letting go of CUE does not stop it.
TEST_F(AutoDjFlow, APreviewOnTheWaitingDeckDoesNotStartAMix)
{
    startOnA();
    ASSERT_TRUE(playUntil([&] { return holds(1, 1) && player(1).isReady() && !session().loading(); }));
    ASSERT_FALSE(player(1).isPlaying());
    player(1).setPosition(player(1).getCuePoint());
    window->deckHeader(1).onCue(true);
    ASSERT_TRUE(player(1).isPlaying()) << "the preview";
    const auto from = player(0).getPosition();
    playUntil([&] { return player(0).getPosition() > from + 0.5; });
    window->refreshTransport();
    EXPECT_FALSE(library().autoDjKey().getButtonText().startsWith("MIX")) << "no mix because of it";
    window->deckHeader(1).onCue(false);
    EXPECT_FALSE(player(1).isPlaying());
    EXPECT_NEAR(player(1).getPosition(), player(1).getCuePoint(), 0.01);

    window->deckHeader(1).onCue(true); // held into the mix
    ASSERT_TRUE(playUntil([&] {
        window->refreshTransport();
        return library().autoDjKey().getButtonText().startsWith("MIX");
    }));
    window->deckHeader(1).onCue(false);
    EXPECT_TRUE(player(1).isPlaying()) << "the mix goes on";
}

// Paused by the DJ, the Auto-DJ holds; a preview on that deck is not its going on.
TEST_F(AutoDjFlow, APreviewOnThePausedDeckIsStillAPause)
{
    startOnA();
    ASSERT_TRUE(playUntil([&] { return holds(1, 1) && player(1).isReady() && !session().loading(); }));
    window->deckHeader(0).onPlay(); // pause
    player(0).setPosition(player(0).getCuePoint());
    const auto held = [&] { return library().hintText().contains("Auto-DJ holds"); };
    ASSERT_TRUE(playUntil(held));
    window->deckHeader(0).onCue(true);
    ASSERT_TRUE(player(0).isPlaying());
    const auto from = player(0).getPosition();
    playUntil([&] { return player(0).getPosition() > from + 0.5; });
    EXPECT_TRUE(held()) << library().hintText();
    window->deckHeader(0).onCue(false);
}

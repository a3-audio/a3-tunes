// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "ui/DeckEngine.h"
#include "ui/DeckHeader.h"
#include "ui/DeckSync.h"
#include "ui/EditorSession.h"
#include "ui/LibraryList.h"
#include "ui/MainWindow.h"
#include "ui/MixerPanel.h"
#include "ui/TunesLook.h"
#include "DeckPlay.h"
#include "MessagePump.h"
#include "TinyA3mkv.h"

#include <EventDocument.h>

#include <gtest/gtest.h>

#include <cmath>
#include <vector>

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

    explicit AutoDjFlow(double seconds = 12.0)
    {
        music.createDirectory();
        const char* const titles[] = {"One", "Two", "Three", "Vier"};
        for (size_t s = 0; s < songs.size(); ++s)
        {
            tiny::Spec spec;
            spec.title = titles[s];
            spec.seconds = seconds;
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

// The strongest sine within 3 % of `hz` (SYNC may still pull the tempo), its amplitude, through a Hann window.
double levelNear(const std::vector<float>& heard, double hz)
{
    double strongest = 0.0;
    const auto n = (double)heard.size();
    for (double f = hz * 0.97; f <= hz * 1.03; f += 1.0)
    {
        double re = 0.0, im = 0.0;
        for (size_t i = 0; i < heard.size(); ++i)
        {
            const auto window = 1.0 - std::cos(juce::MathConstants<double>::twoPi * (double)i / n);
            const auto phase = juce::MathConstants<double>::twoPi * f * (double)i / 44100.0;
            re += window * heard[i] * std::cos(phase);
            im += window * heard[i] * std::sin(phase);
        }
        strongest = std::max(strongest, 2.0 * std::sqrt(re * re + im * im) / n);
    }
    return strongest;
}

// Long enough that a mix of its own accord comes later than one asked for: 40 s, it would begin at about 20 s.
struct AutoDjMixNow : AutoDjFlow
{
    static constexpr double wellBeforeItsTime = 8.0;
    AutoDjMixNow() : AutoDjFlow(40.0) {}

    void startAndLetTheNextWait()
    {
        startOnA();
        ASSERT_TRUE(playUntil([&] { return holds(1, 1) && player(1).isReady() && !session().loading(); }));
        window->refreshTransport();
        ASSERT_FALSE(bothPlay());
    }
    int loadsOf(int deck) { return session().decks().deck(deck).loadGeneration(); }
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

// Load Lock is the DJ's: the Auto-DJ mixes on and loads the deck it left, SHIFT or not.
TEST_F(AutoDjFlow, LoadLockDoesNotStopTheAutoDj)
{
    startOnA();
    window->openFileInto(0, songs[3]);
    EXPECT_TRUE(holds(0, 0)) << "the lock is on";
    ASSERT_TRUE(playUntil([&] { return holds(0, 2) && player(1).isPlaying(); })) << window->status();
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

// The waiting deck is held back before the desk: with its headphone key lit and MIX at CUE the phones stay silent while
// it waits, and once the mix runs they carry the stems it has let in and none it still holds.
TEST_F(AutoDjFlow, TheWaitingDeckIsSilentInThePhonesWithCueLit)
{
    desk().phonesMix.store(0.0f);
    window->mixerPanel().toggleCue(1);
    deckplay::render(session(), 20, blockSize); // past MIX's own glide
    startOnA();
    juce::AudioBuffer<float> buffer(2, blockSize);
    const auto render = [&] {
        session().decks().getNextAudioBlock(juce::AudioSourceChannelInfo(buffer));
        return buffer.getMagnitude(0, blockSize);
    };
    int silentBlocks = 0;
    ASSERT_TRUE(uitest::pumpUntil(
        [&] {
            if (player(1).isPlaying())
                return true;
            for (int b = 0; b < 2; ++b, ++silentBlocks)
                EXPECT_EQ(render(), 0.0f) << "deck B waits, block " << silentBlocks;
            return false;
        },
        20000));
    EXPECT_GT(silentBlocks, 100) << "deck A played meanwhile";

    // Half a second of the mix, with no turn of the window between the blocks: the gates stand.
    std::vector<float> heard;
    while (heard.size() < 22050)
    {
        render();
        heard.insert(heard.end(), buffer.getReadPointer(0), buffer.getReadPointer(0) + blockSize);
    }
    int open = 0, held = 0;
    for (int s = 0; s < Mixer::stems; ++s)
    {
        const auto level = levelNear(heard, 220.0 + 110.0 * (s + 1)); // tiny::sample's pitch of the stem
        const auto isHeld = desk().stemHeldBack(1, s).load();
        ++(isHeld ? held : open);
        EXPECT_TRUE(isHeld ? level < 0.002 : level > 0.02) << "stem " << s << (isHeld ? " is held: " : " is let in: ") << level;
    }
    EXPECT_GT(held, 0);
    EXPECT_GT(open, 0);
    EXPECT_TRUE(desk().channelCue(1).load()) << "the Auto-DJ leaves the keys alone";
    EXPECT_FALSE(desk().channelCue(0).load());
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

TEST_F(AutoDjMixNow, TheKeyMixesTheWaitingTrackNow)
{
    EXPECT_FALSE(library().mixNowKey().isEnabled());
    startAndLetTheNextWait();
    ASSERT_TRUE(library().mixNowKey().isEnabled());
    const auto loads = loadsOf(1);
    library().mixNowKey().onClick();
    EXPECT_TRUE(library().mixNowKey().getToggleState()) << "armed at once";
    ASSERT_TRUE(playUntil([&] { return bothPlay(); }));
    EXPECT_LT(player(0).getPosition(), wellBeforeItsTime);
    EXPECT_TRUE(holds(1, 1));
    EXPECT_EQ(loadsOf(1), loads);
    window->refreshTransport();
    EXPECT_TRUE(library().autoDjKey().getButtonText().startsWith("MIX"));
    EXPECT_FALSE(library().mixNowKey().isEnabled());
    EXPECT_FALSE(library().mixNowKey().getToggleState());
}

TEST_F(AutoDjMixNow, MOnTheKeyboardIsTheKey)
{
    const juce::KeyPress m('m', juce::ModifierKeys(), 'm');
    window->keyPressedInContent(m); // off: nothing
    startAndLetTheNextWait();
    EXPECT_TRUE(window->keyPressedInContent(m));
    EXPECT_TRUE(library().mixNowKey().getToggleState());
    ASSERT_TRUE(playUntil([&] { return bothPlay(); }));
    EXPECT_LT(player(0).getPosition(), wellBeforeItsTime);
}

TEST_F(AutoDjMixNow, InALoopItBlinksAndWaits)
{
    startAndLetTheNextWait();
    player(0).restoreLoop(player(0).getPosition(), player(0).getPosition() + 2.0);
    library().mixNowKey().onClick();
    bool lit = false, dark = false;
    ASSERT_TRUE(playUntil([&] {
        const auto isDark = (bool)library().mixNowKey().getProperties()[TunesLook::blinkDark];
        (isDark ? dark : lit) = true;
        return lit && dark && library().hintText() == "Auto-DJ mixes after the loop on deck A";
    })) << library().hintText();
    EXPECT_FALSE(player(1).isPlaying());
    player(0).clearLoop();
    ASSERT_TRUE(playUntil([&] { return bothPlay(); }));
}

// EDIT's < and > on the deck the Auto-DJ plays: mixed to, not loaded over it.
TEST_F(AutoDjMixNow, PreviousOnThePlayingDeckMixesToThatTrack)
{
    startAndLetTheNextWait();
    auto& previous = window->neighbourKey(0, true);
    ASSERT_TRUE(previous.isEnabled()) << "the list goes round, the library's first track or not";
    EXPECT_TRUE(previous.getTooltip().contains("Auto-DJ"));
    EXPECT_FALSE(window->neighbourKey(1, true).getTooltip().contains("Auto-DJ")) << "the waiting deck's load as ever";
    previous.onClick();
    ASSERT_TRUE(playUntil([&] { return bothPlay(); }));
    EXPECT_LT(player(0).getPosition(), wellBeforeItsTime * 2.0); // a load comes first
    EXPECT_TRUE(holds(0, 0)) << "still the playing track";
    EXPECT_TRUE(holds(1, 3)) << "above the first: the last";
    window->refreshTransport();
    for (int d = 0; d < DeckEngine::decks; ++d)
        for (const auto back : {true, false})
            EXPECT_FALSE(window->neighbourKey(d, back).isEnabled()) << "nothing loaded over a deck of the mix";
    library().autoDjKey().onClick();
    window->refreshTransport();
    EXPECT_FALSE(window->neighbourKey(0, true).isEnabled()) << "the library's first track again";
    EXPECT_TRUE(window->neighbourKey(0, false).isEnabled());
    EXPECT_FALSE(window->neighbourKey(0, false).getTooltip().contains("Auto-DJ"));
}

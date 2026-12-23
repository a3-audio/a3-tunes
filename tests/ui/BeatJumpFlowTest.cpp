// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "ui/DeckEngine.h"
#include "ui/EditorSession.h"
#include "ui/HotCuePads.h"
#include "ui/JumpTile.h"
#include "ui/LoopModel.h"
#include "ui/MainWindow.h"
#include "ui/Quantize.h"
#include "ui/Settings.h"
#include "ui/SettingsWindow.h"
#include "ui/TabBar.h"
#include "DeckPlay.h"
#include "MessagePump.h"
#include "TinyA3mkv.h"

#include <gtest/gtest.h>

// BEAT JUMP in the window with the real players: the tile, the keyboard, the running loop that goes along and the 3D
// events a jump passes or lands on. Beat n of the sets is at 0.5 + n / 2 s (120 BPM).
namespace
{
constexpr int blockSize = 256;
constexpr auto down = juce::Button::buttonDown, up = juce::Button::buttonNormal;

double secondsOf(double beat)
{
    return 0.5 + beat * 0.5;
}

struct BeatJumpFlow : ::testing::Test
{
    tiny::TempDir temp;
    juce::File music = temp.dir.getChildFile("music");
    juce::File config = temp.dir.getChildFile("config");
    juce::File track, gridless;
    std::unique_ptr<MainWindow> window;

    BeatJumpFlow()
    {
        music.createDirectory();
        tiny::Spec spec;
        spec.title = "Track";
        spec.seconds = 30.0; // beats 0 to 59
        a3t::Loop loop;
        loop.slot = 1;
        loop.in = secondsOf(8.0);
        loop.out = secondsOf(12.0);
        spec.loops = {loop};
        // Stem 1 at beat 4 for 16 beats (four bars), stem 2 at beat 20, stem 3 at beat 24.
        spec.events = {tiny::shot(0, 4.0), tiny::shot(1, 20.0), tiny::shot(2, 24.0)};
        track = tiny::write(music, "track", spec);
        tiny::Spec bare;
        bare.title = "Gridless";
        bare.seconds = 20.0;
        bare.grid = false;
        bare.silent = true;
        gridless = tiny::write(music, "gridless", bare);
        window = std::make_unique<MainWindow>(music, temp.dir.getChildFile("library.json"), SettingsPlace{config, {}, {}, {}});
        window->setSize(1366, 768);
        deckplay::prepare(session(), blockSize);
        window->tabBar().select(tabs::Tab::play);
        load(1, track);
        load(0, track);
    }

    ~BeatJumpFlow() override
    {
        for (int d = 0; d < DeckEngine::decks; ++d)
            player(d).pause();
        window.reset();
    }

    EditorSession& session() { return window->session(); }
    StemDeckPlayer& player(int deck) { return session().decks().deck(deck).player(); }
    JumpTile& tile(int deck) { return window->jumpTile(deck); }
    const DeckMotion& motion(int deck) { return session().decks().deck(deck).spatialPorts().motion(); }
    static juce::KeyPress altLeft() { return {juce::KeyPress::leftKey, juce::ModifierKeys::altModifier, 0}; }
    static juce::KeyPress altRight() { return {juce::KeyPress::rightKey, juce::ModifierKeys::altModifier, 0}; }

    void load(int deck, const juce::File& file)
    {
        window->openFileInto(deck, file);
        EXPECT_TRUE(uitest::pumpUntil([&] {
            const auto now = session().trackOf(deck);
            return now != nullptr && now->file == file && !session().loading() && player(deck).isReady();
        }));
        window->refreshTransport();
    }

    void jump(int deck, beatjump::Direction direction)
    {
        auto& key = direction == beatjump::Direction::back ? tile(deck).backKey() : tile(deck).forwardKey();
        key.setState(down);
        key.setState(up);
    }
    void back(int deck) { jump(deck, beatjump::Direction::back); }
    void forward(int deck) { jump(deck, beatjump::Direction::forward); }

    void setSize(int beats)
    {
        while (tile(0).sizeKey().getButtonText().getIntValue() != beats)
            tile(0).sizeKey().onClick();
    }

    // `seconds` of audio; calls `each` after every block.
    void play(double seconds, const std::function<void()>& each = {})
    {
        juce::AudioBuffer<float> buffer(2, blockSize);
        for (int b = 0; b < (int)std::ceil(seconds * tiny::rate / blockSize); ++b)
        {
            session().decks().getNextAudioBlock(juce::AudioSourceChannelInfo(buffer));
            if (each)
                each();
        }
    }

    bool runs(int stem) { return motion(0).progress(stem).has_value(); }
};
} // namespace

TEST_F(BeatJumpFlow, TheTileStandsUnderThePadsOnLiveOnly)
{
    for (const auto size : {juce::Point<int>{1366, 768}, juce::Point<int>{1920, 1080}})
    {
        window->setSize(size.x, size.y);
        for (int d = 0; d < DeckEngine::decks; ++d)
        {
            ASSERT_TRUE(tile(d).isVisible()) << size.x;
            EXPECT_FALSE(tile(d).getBounds().isEmpty()) << size.x;
            EXPECT_GT(tile(d).getY(), window->hotCuePads(d).getBottom()) << size.x;
            EXPECT_EQ(tile(d).getX(), window->hotCuePads(d).getX()) << size.x;
            EXPECT_EQ(tile(d).getWidth(), window->hotCuePads(d).getWidth()) << size.x;
            EXPECT_LT(tile(d).backKey().getX(), tile(d).forwardKey().getX()) << "time runs to the right on both decks";
        }
    }
    window->tabBar().select(tabs::Tab::edit);
    for (int d = 0; d < DeckEngine::decks; ++d)
        EXPECT_FALSE(tile(d).isVisible()) << "EDIT";
}

// QUANTIZE does not touch a jump: whole beats from where the playhead is. Standing or playing, only its own deck.
TEST_F(BeatJumpFlow, AnArrowMovesItsDeckByTheSize)
{
    window->quantize().setOn(true);
    for (int deck = 0; deck < DeckEngine::decks; ++deck)
    {
        player(deck).setPosition(10.123);
        player(1 - deck).setPosition(5.0);
        const auto from = player(deck).getPosition();
        forward(deck);
        EXPECT_NEAR(player(deck).getPosition(), from + 8.0, 1e-6) << "16 beats at the start";
        EXPECT_FALSE(player(deck).isPlaying()) << "a standing deck stands";
        back(deck);
        EXPECT_NEAR(player(deck).getPosition(), from, 1e-6);
        EXPECT_NEAR(player(1 - deck).getPosition(), 5.0, 1e-4);
    }
    player(0).setPosition(10.123);
    player(0).play();
    forward(0);
    EXPECT_TRUE(player(0).isPlaying());
    EXPECT_NEAR(player(0).getPosition(), 18.123, 1e-3);
}

TEST_F(BeatJumpFlow, TheSizeIsBothDecksAndKept)
{
    window->openSettings();
    tile(1).sizeKey().onClick();
    for (int d = 0; d < DeckEngine::decks; ++d)
        EXPECT_EQ(tile(d).sizeKey().getButtonText(), "32") << d;
    EXPECT_EQ(loadSettings(settingsFileIn(config)).settings.jumpBeats, 32);
    window->settingsPanel()->decksPage().jumpKey(0).onClick();
    window->refreshTransport();
    EXPECT_EQ(tile(0).sizeKey().getButtonText(), "1");
    player(0).setPosition(5.0);
    forward(0);
    EXPECT_NEAR(player(0).getPosition(), 5.5, 1e-4);
}

TEST_F(BeatJumpFlow, OutsideTheTrackNothingMovesAndTheStatusSaysWhy)
{
    player(0).setPosition(7.0);
    const auto seeks = player(0).seeks();
    back(0);
    EXPECT_NEAR(player(0).getPosition(), 7.0, 1e-4);
    EXPECT_TRUE(window->status().contains("start")) << window->status();
    player(0).setPosition(25.0);
    forward(0);
    EXPECT_NEAR(player(0).getPosition(), 25.0, 1e-4);
    EXPECT_TRUE(window->status().contains("end")) << window->status();
    EXPECT_EQ(player(0).seeks(), seeks + 1) << "only the test's own";
}

TEST_F(BeatJumpFlow, WithoutAGridTheKeysAreGreyAndTheKeyboardDoesNothing)
{
    load(0, gridless);
    EXPECT_FALSE(tile(0).forwardKey().isEnabled());
    EXPECT_TRUE(tile(1).forwardKey().isEnabled());
    player(0).setPosition(3.0);
    window->selectDeck(0);
    EXPECT_TRUE(window->keyPressedInContent(altRight()));
    EXPECT_NEAR(player(0).getPosition(), 3.0, 1e-4);
}

TEST_F(BeatJumpFlow, AltLeftAndRightJumpTheSelectedDeck)
{
    player(0).setPosition(5.0);
    player(1).setPosition(5.0);
    window->selectDeck(1);
    EXPECT_TRUE(window->keyPressedInContent(altRight()));
    EXPECT_NEAR(player(1).getPosition(), 13.0, 1e-4);
    EXPECT_NEAR(player(0).getPosition(), 5.0, 1e-4);
    window->keysReleasedInContent();
    EXPECT_TRUE(window->keyPressedInContent(altLeft()));
    EXPECT_NEAR(player(1).getPosition(), 5.0, 1e-4);
    window->keyPressedInContent(juce::KeyPress(juce::KeyPress::rightKey));
    EXPECT_NEAR(player(1).getPosition(), 5.0, 1e-4) << "without Alt it is the shot keys'";
}

TEST_F(BeatJumpFlow, AJumpMovesTheRunningLoop)
{
    window->hotCuePads(0).pressPad(1); // beats 8 to 12
    player(0).setPosition(secondsOf(10.0));
    const auto seeks = player(0).seeks();
    forward(0);
    EXPECT_EQ(player(0).seeks(), seeks + 1) << "one jump, the loop's bounds without one";
    ASSERT_TRUE(player(0).hasLoop());
    EXPECT_NEAR(player(0).getLoop().getStart(), secondsOf(24.0), 1e-3);
    EXPECT_NEAR(player(0).getLoop().getEnd(), secondsOf(28.0), 1e-3);
    EXPECT_NEAR(player(0).getPosition(), secondsOf(26.0), 1e-3) << "at its place in the loop";
    EXPECT_TRUE(window->loops(0).running());
    EXPECT_DOUBLE_EQ(window->loops(0).rangeOf(1)->in, secondsOf(8.0)) << "the pad's loop as saved";
    EXPECT_FALSE(window->hasUnsavedEdits());
    const auto wraps = player(0).loopWraps();
    play(2.5);
    EXPECT_GT(player(0).loopWraps(), wraps);
    EXPECT_GE(player(0).getPosition(), secondsOf(24.0) - 1e-3);
    back(0);
    back(0); // the loop would begin before the track
    EXPECT_NEAR(player(0).getLoop().getStart(), secondsOf(8.0), 1e-3);
    window->hotCuePads(0).pressPad(1);
    EXPECT_NEAR(player(0).getPosition(), secondsOf(8.0), 1e-3) << "the pad starts its own";
}

TEST_F(BeatJumpFlow, AJumpDoesNotFireTheEventsBetween)
{
    player(0).setPosition(secondsOf(15.5));
    player(0).play();
    play(0.1);
    forward(0); // over 20 and 24
    ASSERT_GT(player(0).getPosition(), secondsOf(31.0));
    bool fired = false;
    play(1.0, [&] { fired = fired || runs(1) || runs(2); });
    EXPECT_FALSE(fired);
}

TEST_F(BeatJumpFlow, AJumpFiresTheEventItLandsOn)
{
    player(0).setPosition(secondsOf(8.0));
    player(0).play();
    forward(0); // onto 24
    EXPECT_NEAR(player(0).getPosition(), secondsOf(24.0), 1e-3);
    play(0.1);
    EXPECT_TRUE(runs(2));
    EXPECT_FALSE(runs(1)) << "20 was jumped over";
}

// A shot counts its own time: it goes on over the jump and ends when it would have.
TEST_F(BeatJumpFlow, AJumpLetsARunningShotFinish)
{
    player(0).setPosition(secondsOf(3.5));
    player(0).play();
    play(2.25); // to beat 8: four beats into the shot's sixteen
    ASSERT_TRUE(runs(0));
    const auto before = motion(0).progress(0)->first;
    setSize(32);
    forward(0);
    ASSERT_GT(player(0).getPosition(), secondsOf(39.0));
    play(0.5);
    ASSERT_TRUE(runs(0)) << "still running, 32 beats further";
    EXPECT_NEAR(motion(0).progress(0)->first, before + 1, 1);
    play(6.5);
    EXPECT_FALSE(runs(0)) << "ended after its sixteen beats";
}

// LISTEN EVENT's loop is no loop of the DJ's: a jump leaves it.
TEST_F(BeatJumpFlow, AJumpEndsListening)
{
    window->selectDeck(0);
    window->tabBar().select(tabs::Tab::edit);
    window->document()->select(0);
    window->refreshTransport();
    window->listenKey().onClick();
    ASSERT_TRUE(player(0).hasLoop());
    const auto from = player(0).getPosition();
    window->keyPressedInContent(altRight());
    EXPECT_FALSE(player(0).hasLoop());
    EXPECT_NEAR(player(0).getPosition(), from + 8.0, 1e-3);
}

// Pictures of LIVE for the smoke test when A3TUNES_TEST_PICTURES names a folder.
TEST_F(BeatJumpFlow, PicturesWhenAsked)
{
    const auto folder = juce::SystemStats::getEnvironmentVariable("A3TUNES_TEST_PICTURES", {});
    if (folder.isEmpty())
        GTEST_SKIP() << "A3TUNES_TEST_PICTURES is not set";
    load(1, gridless);
    for (const auto size : {juce::Point<int>{1366, 768}, juce::Point<int>{1920, 1080}})
    {
        window->setSize(size.x, size.y);
        window->refreshTransport();
        auto* content = window->getContentComponent();
        const auto out = juce::File(folder).getChildFile("beat-jump-" + juce::String(size.x) + ".png");
        out.deleteFile();
        juce::FileOutputStream stream(out);
        ASSERT_TRUE(stream.openedOk());
        EXPECT_TRUE(juce::PNGImageFormat().writeImageToStream(content->createComponentSnapshot(content->getLocalBounds()), stream));
    }
}

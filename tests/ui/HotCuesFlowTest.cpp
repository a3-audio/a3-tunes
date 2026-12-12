// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
// Hot cues in the window (slice 2): pads A-H of each deck, set / jump-and-play / delete, the strip's
// flags, the keys, load and save with the file's other cues kept.
#include "ui/DeckEngine.h"
#include "ui/DeckHeader.h"
#include "ui/HotCuePads.h"
#include "ui/HotCues.h"
#include "ui/MainWindow.h"
#include "ui/DeckOverview.h"
#include "ui/ShiftKey.h"
#include "ui/TabBar.h"
#include "ui/ShotKeys.h"
#include "ui/WaveformStrip.h"
#include "DeckPlay.h"
#include "MessagePump.h"
#include "TinyA3mkv.h"

#include <EventDocument.h>
#include <a3t/Reader.h>

#include <gtest/gtest.h>

namespace
{
constexpr int blockSize = 256;

a3t::Cue cueAt(a3t::Cue::Kind kind, int slot, double time, const juce::String& colour = {}, const juce::String& name = {})
{
    a3t::Cue c;
    c.kind = kind;
    c.slot = slot;
    c.time = time;
    c.colour = colour;
    c.name = name;
    return c;
}

struct HotCuesFlow : ::testing::Test
{
    tiny::TempDir temp;
    juce::File music = temp.dir.getChildFile("music");
    juce::File four, two, gridless, withCues;
    std::unique_ptr<MainWindow> window;

    HotCuesFlow()
    {
        music.createDirectory();
        tiny::Spec a;
        a.title = "Four";
        a.seconds = 6.0;
        four = tiny::write(music, "four", a);
        tiny::Spec b;
        b.title = "Two";
        b.stems = 2;
        b.seconds = 6.0;
        two = tiny::write(music, "two", b);
        tiny::Spec c;
        c.title = "Gridless";
        c.seconds = 6.0;
        c.grid = false;
        gridless = tiny::write(music, "gridless", c);
        tiny::Spec d;
        d.title = "Cued";
        d.seconds = 6.0;
        d.cues = {cueAt(a3t::Cue::Kind::memory, 0, 0.5, "", "mem"), cueAt(a3t::Cue::Kind::hot, 0, 1.0, "#ff0000"),
                  cueAt(a3t::Cue::Kind::hot, 3, 2.5), cueAt(a3t::Cue::Kind::hot, 9, 4.0, "", "ninth"),
                  cueAt(a3t::Cue::Kind::load, 1, 0.25)};
        withCues = tiny::write(music, "cued", d);
        window = std::make_unique<MainWindow>(music, temp.dir.getChildFile("library.json"));
        deckplay::prepare(session(), blockSize);
    }

    ~HotCuesFlow() override
    {
        for (int d = 0; d < DeckEngine::decks; ++d)
            session().decks().deck(d).player().pause();
    }

    EditorSession& session() { return window->session(); }
    StemDeckPlayer& player(int deck) { return session().decks().deck(deck).player(); }

    bool loads(int deck, const juce::File& file)
    {
        window->openFileInto(deck, file);
        return uitest::pumpUntil([&] {
            const auto track = session().trackOf(deck);
            return track != nullptr && track->file == file && !session().loading() && player(deck).isReady();
        });
    }

    void pad(int deck, int index) { window->hotCuePads(deck).pressPad(index); }
};
} // namespace

TEST_F(HotCuesFlow, EachDeckHasARowOfPadsInItsColumn)
{
    ASSERT_TRUE(loads(0, four)); // brings the PLAY page up
    for (int d = 0; d < 2; ++d)
    {
        const auto header = window->deckHeader(d).getBounds();
        const auto row = window->hotCuePads(d).getBounds();
        EXPECT_TRUE(window->hotCuePads(d).isVisible());
        EXPECT_GE(row.getX(), header.getX()) << "in the deck's column";
        EXPECT_LE(row.getRight(), header.getRight());
        EXPECT_GE(row.getY(), header.getBottom());
        EXPECT_GE(row.getY(), window->deckOverview(d).getBottom()) << "under the deck's overview: the HOTCUE tile";
        EXPECT_GT(row.getHeight(), row.getWidth()) << "a tile of four rows of two pads, taller than wide";
    }
    EXPECT_LT(window->hotCuePads(0).getRight(), window->hotCuePads(1).getX() + 1);
}

TEST_F(HotCuesFlow, AnEmptyPadSetsACueAtThePlayheadAndTheStripShowsIt)
{
    ASSERT_TRUE(loads(0, four));
    player(0).setPosition(1.25);
    window->shotKeys().setQuantize(false);
    pad(0, 2);
    EXPECT_TRUE(window->hotCues(0).isSet(2));
    EXPECT_NEAR(window->hotCues(0).timeOf(2), 1.25, 1e-3);
    EXPECT_NEAR(player(0).getPosition(), 1.25, 1e-3) << "setting does not move the deck";
    EXPECT_FALSE(player(0).isPlaying());
    EXPECT_TRUE(window->hotCuePads(0).padSet(2));
    EXPECT_EQ(window->strip().flagCount(), 1);
    EXPECT_TRUE(window->hasUnsavedEdits());
    EXPECT_TRUE(window->status().contains("Hot cue C set")) << window->status();
}

TEST_F(HotCuesFlow, ASetPadJumpsAndPlaysAtOnceEvenWhenStopped)
{
    ASSERT_TRUE(loads(0, four));
    window->shotKeys().setQuantize(false);
    player(0).setPosition(2.0);
    pad(0, 0);                      // set at 2.0
    player(0).setPosition(4.5);
    ASSERT_FALSE(player(0).isPlaying());
    pad(0, 0);
    EXPECT_TRUE(player(0).isPlaying()) << "plays at once from a stop";
    EXPECT_NEAR(player(0).getPosition(), 2.0, 1e-3);
    // Playing: it jumps back there and goes on.
    player(0).setPosition(5.0);
    pad(0, 0);
    EXPECT_TRUE(player(0).isPlaying());
    EXPECT_NEAR(player(0).getPosition(), 2.0, 1e-3);
}

TEST_F(HotCuesFlow, TheJumpLandsOnTheCuesFrame)
{
    ASSERT_TRUE(loads(0, four));
    window->shotKeys().setQuantize(true);
    player(0).setPosition(1.02); // 120 BPM, first beat 0.5: the nearest beat is 1.0
    pad(0, 1);
    EXPECT_DOUBLE_EQ(window->hotCues(0).timeOf(1), 1.0);
    player(0).setPosition(3.3);
    pad(0, 1);
    EXPECT_EQ((juce::int64)std::llround(player(0).getPosition() * 44100.0), 44100) << "sample exact on the beat";
}

TEST_F(HotCuesFlow, QuantizeOffSetsExactlyAtThePlayhead)
{
    ASSERT_TRUE(loads(0, four));
    window->shotKeys().setQuantize(false);
    player(0).setPosition(1.02);
    pad(0, 0);
    EXPECT_NEAR(window->hotCues(0).timeOf(0), 1.02, 1e-3);
}

TEST_F(HotCuesFlow, AGridlessTrackStillTakesPadsUnquantised)
{
    ASSERT_TRUE(loads(0, gridless));
    window->shotKeys().setQuantize(true);
    player(0).setPosition(1.02);
    pad(0, 0);
    EXPECT_NEAR(window->hotCues(0).timeOf(0), 1.02, 1e-3);
    player(0).setPosition(3.0);
    pad(0, 0);
    EXPECT_NEAR(player(0).getPosition(), 1.02, 1e-3);
    EXPECT_TRUE(player(0).isPlaying());
}

TEST_F(HotCuesFlow, ACueAtTheStartAndOneBeyondTheEnd)
{
    ASSERT_TRUE(loads(0, four));
    window->shotKeys().setQuantize(false);
    player(0).setPosition(0.0);
    pad(0, 0);
    EXPECT_TRUE(window->hotCues(0).isSet(0));
    EXPECT_DOUBLE_EQ(window->hotCues(0).timeOf(0), 0.0);
    player(0).setPosition(1000.0); // clamped by the player to the end
    pad(0, 1);
    EXPECT_TRUE(window->hotCues(0).isSet(1));
    EXPECT_LT(window->hotCues(0).timeOf(1), 6.0);
}

// Review focus 3: B stopped, A playing; B's pad starts B only and does not select it.
TEST_F(HotCuesFlow, APadOnTheStoppedDeckStartsOnlyThatDeck)
{
    ASSERT_TRUE(loads(0, four));
    ASSERT_TRUE(loads(1, two));
    window->selectDeck(0);
    window->shotKeys().setQuantize(false);
    player(1).setPosition(2.0);
    pad(1, 4);
    player(1).pause();
    player(1).setPosition(0.0);
    player(0).play();
    const auto seeksA = player(0).seeks();
    pad(1, 4);
    EXPECT_TRUE(player(1).isPlaying());
    EXPECT_NEAR(player(1).getPosition(), 2.0, 1e-3);
    EXPECT_TRUE(player(0).isPlaying());
    EXPECT_EQ(player(0).seeks(), seeksA) << "A is not touched";
    EXPECT_EQ(session().transport().selected(), 0) << "B stays unselected";
    EXPECT_TRUE(window->hotCues(1).isSet(4));
    EXPECT_FALSE(window->hotCues(0).isSet(4));
}

// EDIT keeps the DELETE key (PLAY's tile has none: SHIFT and a pad).
TEST_F(HotCuesFlow, OnEditDeleteIsAVisibleToggleThenThePad)
{
    ASSERT_TRUE(loads(0, four));
    window->tabBar().select(tabs::Tab::edit);
    window->shotKeys().setQuantize(false);
    player(0).setPosition(1.0);
    pad(0, 3);
    window->hotCuePads(0).pressDelete();
    EXPECT_TRUE(window->hotCuePads(0).deleteLit());
    pad(0, 3);
    EXPECT_FALSE(window->hotCues(0).isSet(3));
    EXPECT_FALSE(window->hotCuePads(0).deleteLit());
    EXPECT_EQ(window->strip().flagCount(), 0);
    EXPECT_FALSE(player(0).isPlaying()) << "a delete does not play";
    // Armed, then toggled off again: the pad jumps as usual.
    pad(0, 3);
    window->hotCuePads(0).pressDelete();
    window->hotCuePads(0).pressDelete();
    EXPECT_FALSE(window->hotCuePads(0).deleteLit());
}

// PLAY has no DELETE key: SHIFT (a tap, a latch) and then a pad deletes that cue, and the latch is used up.
TEST_F(HotCuesFlow, ShiftThenAPadDeletesThatCueAndLetsGo)
{
    ASSERT_TRUE(loads(0, four));
    window->shotKeys().setQuantize(false);
    player(0).setPosition(1.0);
    pad(0, 3);
    ASSERT_TRUE(window->hotCues(0).isSet(3));
    window->shiftKey().state().toggle();
    pad(0, 3);
    EXPECT_FALSE(window->hotCues(0).isSet(3)) << "deleted";
    EXPECT_FALSE(window->shiftKey().state().latched()) << "SHIFT let go";
    EXPECT_FALSE(player(0).isPlaying()) << "a delete does not play";
    pad(0, 3);
    EXPECT_TRUE(window->hotCues(0).isSet(3)) << "the next press is a plain one again";
}

// One SHIFT for the window (mockup tunes-edit-3d): armed once, it serves whichever deck's pad is pressed next.
TEST_F(HotCuesFlow, TheOneShiftServesEitherDecksPad)
{
    ASSERT_TRUE(loads(0, four));
    ASSERT_TRUE(loads(1, four));
    window->shotKeys().setQuantize(false);
    player(1).setPosition(1.0);
    pad(1, 2);
    ASSERT_TRUE(window->hotCues(1).isSet(2));
    window->shiftKey().state().toggle();
    pad(1, 2);
    EXPECT_FALSE(window->hotCues(1).isSet(2)) << "deck B's cue went with the global SHIFT";
}

TEST_F(HotCuesFlow, ReleasingAPadDoesNothing)
{
    ASSERT_TRUE(loads(0, four));
    window->shotKeys().setQuantize(false);
    player(0).setPosition(2.0);
    pad(0, 0);
    pad(0, 0);
    EXPECT_TRUE(player(0).isPlaying());
    window->shotKeys().keysReleased();
    EXPECT_TRUE(player(0).isPlaying());
}

TEST_F(HotCuesFlow, TheFilesHotCuesLoadWithTheTrack)
{
    ASSERT_TRUE(loads(0, withCues));
    EXPECT_TRUE(window->hotCues(0).isSet(0));
    EXPECT_TRUE(window->hotCues(0).isSet(3));
    EXPECT_FALSE(window->hotCues(0).isSet(1));
    EXPECT_EQ(window->hotCuePads(0).padColour(0), juce::Colour(0xffff0000));
    EXPECT_EQ(window->hotCuePads(0).padColour(3), HotCues::defaultColour());
    EXPECT_FALSE(window->hasUnsavedEdits());
    EXPECT_EQ(window->strip().flagCount(), 5) << "every cue is on the strip";
}

TEST_F(HotCuesFlow, SaveWritesHotCuesAndKeepsTheOtherCues)
{
    ASSERT_TRUE(loads(0, withCues));
    window->shotKeys().setQuantize(false);
    const auto before = a3t::openTrack(withCues).data;
    player(0).setPosition(3.0);
    pad(0, 5);                                   // new
    window->shiftKey().state().toggle();       // SHIFT, then the pad: deleted
    pad(0, 3);                                   // slot 3 gone
    ASSERT_TRUE(window->hasUnsavedEdits());
    EXPECT_TRUE(window->keyPressedInContent(juce::KeyPress('s', juce::ModifierKeys::commandModifier, 0)));
    EXPECT_FALSE(window->hasUnsavedEdits());
    EXPECT_TRUE(window->status().contains("Saved")) << window->status();

    const auto after = a3t::openTrack(withCues).data;
    EXPECT_EQ(after.revision, before.revision + 1);
    ASSERT_EQ(after.cues.size(), 5u);
    EXPECT_TRUE(hotcues::same(after.cues[0], before.cues[0])) << "memory cue";
    EXPECT_TRUE(hotcues::same(after.cues[1], before.cues[1])) << "slot 0 as it was";
    EXPECT_TRUE(hotcues::same(after.cues[2], before.cues[3])) << "slot 9 as it was";
    EXPECT_TRUE(hotcues::same(after.cues[3], before.cues[4])) << "load cue";
    EXPECT_EQ(after.cues[4].slot, 5);
    EXPECT_NEAR(after.cues[4].time, 3.0, 1e-3);
    // A reload shows what was saved.
    ASSERT_TRUE(loads(1, withCues));
    EXPECT_TRUE(window->hotCues(1).isSet(5));
    EXPECT_FALSE(window->hotCues(1).isSet(3));
}

TEST_F(HotCuesFlow, ASaveWithoutAnEditWritesNothing)
{
    ASSERT_TRUE(loads(0, withCues));
    EXPECT_FALSE(window->saveEdits());
}

// Review focus 4: loading another track into a deck with unsaved cues asks first; discarding drops them.
TEST_F(HotCuesFlow, LoadingAnotherTrackAsksAboutUnsavedCues)
{
    ASSERT_TRUE(loads(0, four));
    window->shotKeys().setQuantize(false);
    pad(0, 0);
    int asked = 0;
    window->askAboutUnsaved = [&](std::function<void(MainWindow::UnsavedChoice)> reply) {
        ++asked;
        reply(MainWindow::UnsavedChoice::discard);
    };
    ASSERT_TRUE(loads(0, two));
    EXPECT_EQ(asked, 1);
    EXPECT_FALSE(window->hotCues(0).isSet(0)) << "the old track's cues are gone";
    EXPECT_TRUE(a3t::openTrack(four).data.cues.empty()) << "and were not written";
}

TEST_F(HotCuesFlow, SavingFromThePromptWritesTheCues)
{
    ASSERT_TRUE(loads(0, four));
    window->shotKeys().setQuantize(false);
    player(0).setPosition(2.0);
    pad(0, 0);
    window->askAboutUnsaved = [&](std::function<void(MainWindow::UnsavedChoice)> reply) {
        reply(MainWindow::UnsavedChoice::save);
    };
    ASSERT_TRUE(loads(0, two));
    const auto cues = a3t::openTrack(four).data.cues;
    ASSERT_EQ(cues.size(), 1u);
    EXPECT_NEAR(cues[0].time, 2.0, 1e-3);
}

TEST_F(HotCuesFlow, CuesOfADeckNotShownKeepTheirEditsAndAskOnClose)
{
    ASSERT_TRUE(loads(0, four));
    ASSERT_TRUE(loads(1, two));
    window->shotKeys().setQuantize(false);
    window->selectDeck(0);
    pad(0, 0);
    window->selectDeck(1);
    EXPECT_TRUE(window->hotCues(0).isSet(0));
    EXPECT_TRUE(window->hasUnsavedEdits()) << "A's cue edit counts while B is shown";
    EXPECT_EQ(window->strip().flagCount(), 0) << "the strip shows B's";
    window->selectDeck(0);
    EXPECT_EQ(window->strip().flagCount(), 1);
}

TEST_F(HotCuesFlow, AltDigitsPressThePadsOfTheSelectedDeckAndShotKeysAreLeftAlone)
{
    ASSERT_TRUE(loads(0, four));
    ASSERT_TRUE(loads(1, two));
    window->shotKeys().setQuantize(false);
    window->selectDeck(1);
    const auto alt = juce::ModifierKeys::altModifier;
    EXPECT_TRUE(window->keyPressedInContent(juce::KeyPress('3', alt, '3')));
    EXPECT_TRUE(window->hotCues(1).isSet(2));
    EXPECT_FALSE(window->hotCues(0).isSet(2));
    EXPECT_TRUE(window->keyPressedInContent(juce::KeyPress('8', alt, '8')));
    EXPECT_TRUE(window->hotCues(1).isSet(7));
    EXPECT_FALSE(window->keyPressedInContent(juce::KeyPress('9', alt, '9'))) << "there are eight pads";

    EXPECT_TRUE(window->keyPressedInContent(juce::KeyPress(juce::KeyPress::deleteKey, alt, 0)));
    EXPECT_TRUE(window->hotCuePads(1).deleteLit());
    EXPECT_TRUE(window->keyPressedInContent(juce::KeyPress('3', alt, '3')));
    EXPECT_FALSE(window->hotCues(1).isSet(2));

    // A plain digit is still the shot keys' stem key, and pads are untouched by it.
    const auto setBefore = window->hotCues(1).isSet(0);
    EXPECT_TRUE(window->keyPressedInContent(juce::KeyPress('1', 0, '1')));
    EXPECT_EQ(window->hotCues(1).isSet(0), setBefore);
}

TEST_F(HotCuesFlow, AnEmptyDeckTakesNoPad)
{
    window->hotCuePads(0).pressPad(0);
    EXPECT_FALSE(window->hotCues(0).isSet(0));
    EXPECT_FALSE(window->hotCuePads(0).enabled());
}

// Pictures for the smoke test and the report when A3TUNES_TEST_PICTURES names a folder; A3TUNES_TEST_SET_A
// (a COPY of a real set) takes the fixture's place.
TEST_F(HotCuesFlow, PicturesWhenAsked)
{
    const auto folder = juce::SystemStats::getEnvironmentVariable("A3TUNES_TEST_PICTURES", {});
    if (folder.isEmpty())
        GTEST_SKIP() << "A3TUNES_TEST_PICTURES is not set";
    const auto set = juce::File(juce::SystemStats::getEnvironmentVariable("A3TUNES_TEST_SET_A", four.getFullPathName()));
    window->setSize(1440, 900);
    ASSERT_TRUE(loads(0, set));
    window->shotKeys().setQuantize(true);
    const auto length = player(0).getLength();
    for (int pad = 0; pad < 5; ++pad)
    {
        player(0).setPosition(length * (0.08 + 0.15 * pad));
        window->hotCuePads(0).pressPad(pad);
    }
    window->shiftKey().state().toggle();
    player(0).setPosition(length * 0.2);
    window->refreshTransport();

    const auto picture = [&](const juce::String& name) {
        auto* content = window->getContentComponent();
        const auto image = content->createComponentSnapshot(content->getLocalBounds());
        const auto out = juce::File(folder).getChildFile(name);
        out.deleteFile();
        juce::FileOutputStream stream(out);
        ASSERT_TRUE(stream.openedOk());
        EXPECT_TRUE(juce::PNGImageFormat().writeImageToStream(image, stream));
    };
    picture("hot-cues-shift-armed.png");
    window->shiftKey().state().toggle();
    player(0).setPosition(length * 0.5);
    window->refreshTransport();
    picture("hot-cues-set.png");
}

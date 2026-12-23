// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
// Loops slice 2: the deck's loops in the window with the real player. The window puts a loop into the player
// with restoreLoop only (never setLoop, whose own quantize could disagree with the model's): the position
// wraps, loopWraps rises, and a shot inside the loop fires on every pass.
#include "ui/CuePage.h"
#include "ui/DeckEngine.h"
#include "ui/DeckOverview.h"
#include "ui/WaveformStrip.h"
#include "ui/HotCuePads.h"
#include "ui/HotCues.h"
#include "ui/LoopModel.h"
#include "ui/DeckTempoRow.h"
#include "ui/MainWindow.h"
#include "ui/ShiftKey.h"
#include "ui/Quantize.h"
#include "ui/TabBar.h"
#include "ui/TrackPages.h"
#include "DeckPlay.h"
#include "MessagePump.h"
#include "TinyA3mkv.h"

#include <gtest/gtest.h>

namespace
{
constexpr int blockSize = 256;

a3t::Cue hotCue(int slot, double time)
{
    a3t::Cue c;
    c.kind = a3t::Cue::Kind::hot;
    c.slot = slot;
    c.time = time;
    return c;
}

a3t::Loop padLoop(int slot, double in, double out)
{
    a3t::Loop l;
    l.slot = slot;
    l.in = in;
    l.out = out;
    return l;
}

struct LoopFlow : ::testing::Test
{
    tiny::TempDir temp;
    juce::File music = temp.dir.getChildFile("music");
    juce::File plain, looped;
    std::unique_ptr<MainWindow> window;

    LoopFlow()
    {
        music.createDirectory();
        tiny::Spec a;
        a.title = "Plain";
        a.seconds = 6.0;
        plain = tiny::write(music, "plain", a);
        tiny::Spec b;
        b.title = "Looped";
        b.seconds = 6.0;
        b.cues = {hotCue(0, 3.0)};
        b.loops = {padLoop(1, 0.75, 1.75)}; // pad B: a loop without its cue in the file
        b.events = {tiny::shot(0, 1.0)};    // beat 1: 1.0 s, inside B's loop; four bars long
        looped = tiny::write(music, "looped", b);
        window = std::make_unique<MainWindow>(music, temp.dir.getChildFile("library.json"));
        deckplay::prepare(session(), blockSize);
    }

    ~LoopFlow() override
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

    void blocks(int count)
    {
        juce::AudioBuffer<float> buffer(2, blockSize);
        for (int b = 0; b < count; ++b)
            session().decks().getNextAudioBlock(juce::AudioSourceChannelInfo(buffer));
    }

    static int blocksFor(double seconds) { return (int)std::ceil(seconds * tiny::rate / blockSize); }
};
} // namespace

TEST_F(LoopFlow, APadThatHoldsALoopStartsItAndThePositionWraps)
{
    ASSERT_TRUE(loads(0, looped));
    EXPECT_TRUE(window->hotCues(0).isSet(1)) << "the loop's pad shows a cue at its in";
    EXPECT_DOUBLE_EQ(window->hotCues(0).timeOf(1), 0.75);
    EXPECT_FALSE(window->hasUnsavedEdits()) << "reading the file is not an edit";
    window->hotCuePads(0).pressPad(1);
    ASSERT_TRUE(player(0).hasLoop());
    EXPECT_NEAR(player(0).getLoop().getStart(), 0.75, 1e-3);
    EXPECT_NEAR(player(0).getLoop().getEnd(), 1.75, 1e-3);
    EXPECT_TRUE(player(0).isPlaying());
    EXPECT_TRUE(window->loops(0).running());
    const auto wraps = player(0).loopWraps();
    blocks(blocksFor(2.5));
    EXPECT_GE(player(0).loopWraps(), wraps + 2) << "two passes and more";
    EXPECT_GE(player(0).getPosition(), 0.75 - 1e-3);
    EXPECT_LT(player(0).getPosition(), 1.75);
}

TEST_F(LoopFlow, InAndOutMakeALoopThatLoopEndsAndStartsAgain)
{
    ASSERT_TRUE(loads(0, plain));
    window->quantize().setOn(false);
    player(0).setPosition(1.0);
    window->pressLoopIn(0);
    EXPECT_FALSE(player(0).hasLoop()) << "IN alone loops nothing";
    player(0).setPosition(1.6);
    window->pressLoopOut(0);
    ASSERT_TRUE(player(0).hasLoop());
    EXPECT_NEAR(player(0).getLoop().getStart(), 1.0, 1e-3);
    EXPECT_NEAR(player(0).getLoop().getEnd(), 1.6, 1e-3);
    EXPECT_FALSE(window->hasUnsavedEdits()) << "a memory loop is not saved";

    player(0).play();
    window->pressLoop(0);
    EXPECT_FALSE(player(0).hasLoop()) << "LOOP ends it";
    EXPECT_FALSE(window->loops(0).running());
    player(0).setPosition(4.0);
    window->pressLoop(0);
    EXPECT_TRUE(player(0).hasLoop()) << "and starts it again";
    EXPECT_NEAR(player(0).getPosition(), 1.0, 1e-3) << "reloop: from its in";
}

TEST_F(LoopFlow, QuantisedInAndOutLandOnTheBeats)
{
    ASSERT_TRUE(loads(0, plain));
    window->quantize().setOn(true);
    player(0).setPosition(1.02); // 120 BPM from 0.5 s: the beat is 1.0
    window->pressLoopIn(0);
    player(0).setPosition(1.93);
    window->pressLoopOut(0);
    ASSERT_TRUE(player(0).hasLoop());
    EXPECT_NEAR(player(0).getLoop().getStart(), 1.0, 1e-4);
    EXPECT_NEAR(player(0).getLoop().getEnd(), 2.0, 1e-4);
}

TEST_F(LoopFlow, APlainCueJumpsOutOfARunningLoop)
{
    ASSERT_TRUE(loads(0, looped));
    window->hotCuePads(0).pressPad(1);
    ASSERT_TRUE(player(0).hasLoop());
    window->hotCuePads(0).pressPad(0); // a plain cue at 3.0
    EXPECT_FALSE(player(0).hasLoop());
    EXPECT_NEAR(player(0).getPosition(), 3.0, 1e-3);
    EXPECT_FALSE(window->loops(0).running());
}

TEST_F(LoopFlow, AnEmptyPadStoresTheRunningLoop)
{
    ASSERT_TRUE(loads(0, plain));
    window->quantize().setOn(false);
    player(0).setPosition(2.0);
    window->pressLoopIn(0);
    player(0).setPosition(3.0);
    window->pressLoopOut(0);
    window->hotCuePads(0).pressPad(4);
    EXPECT_TRUE(window->loops(0).hasLoop(4));
    EXPECT_DOUBLE_EQ(window->hotCues(0).timeOf(4), 2.0);
    EXPECT_TRUE(player(0).hasLoop()) << "it plays on";
    EXPECT_TRUE(window->hasUnsavedEdits());
    EXPECT_TRUE(window->status().contains("E")) << window->status();
}

TEST_F(LoopFlow, AShotInsideTheLoopFiresOnEveryPass)
{
    ASSERT_TRUE(loads(0, looped));
    window->hotCuePads(0).pressPad(1); // 0.75 .. 1.75, the shot at 1.0
    const auto& motion = session().decks().deck(0).spatialPorts().motion();
    const auto wraps = player(0).loopWraps();
    int furthest = -1;
    int restarts = 0;
    int last = -1;
    for (int b = 0; b < blocksFor(4.5); ++b)
    {
        blocks(1);
        if (const auto progress = motion.progress(0))
        {
            furthest = std::max(furthest, progress->first);
            if (progress->first < last)
                ++restarts;
            last = progress->first;
        }
    }
    EXPECT_GE(player(0).loopWraps(), wraps + 3);
    EXPECT_GE(furthest, 0) << "the shot fired";
    // Progress counts beats from 1; a pass is two beats, so a shot started again each pass never reads past 3 of
    // its sixteen.
    EXPECT_LE(furthest, 3) << "it starts again each pass";
    EXPECT_GE(restarts, 2);
}

TEST_F(LoopFlow, ANewTrackEndsTheLoop)
{
    ASSERT_TRUE(loads(0, looped));
    window->hotCuePads(0).pressPad(1);
    ASSERT_TRUE(player(0).hasLoop());
    window->shiftKey().state().toggle(); // the pad started the deck (Load Lock)
    ASSERT_TRUE(loads(0, plain));
    EXPECT_FALSE(player(0).hasLoop());
    EXPECT_FALSE(window->loops(0).running());
    EXPECT_FALSE(window->loops(0).current().has_value());
}

// LIVE's PITCH tile: IN, OUT and LOOP are the deck's; LOOP is lit while its loop runs, IN while a start is marked.
TEST_F(LoopFlow, ThePitchTilesKeysDriveTheLoopAndShowIt)
{
    ASSERT_TRUE(loads(0, plain));
    window->quantize().setOn(false);
    auto& row = window->tempoRow(0);
    EXPECT_TRUE(row.loopKey().isVisible()) << "on the PLAY page's tile";
    EXPECT_FALSE(row.loopKey().isEnabled()) << "no loop yet";
    player(0).setPosition(1.0);
    row.loopInKey().onClick();
    EXPECT_TRUE(row.loopInKey().getToggleState());
    player(0).setPosition(2.0);
    row.loopOutKey().onClick();
    EXPECT_TRUE(player(0).hasLoop());
    EXPECT_TRUE(row.loopKey().getToggleState());
    EXPECT_FALSE(row.loopInKey().getToggleState());
    row.loopKey().onClick();
    EXPECT_FALSE(player(0).hasLoop());
    EXPECT_FALSE(row.loopKey().getToggleState());
    EXPECT_TRUE(row.loopKey().isEnabled()) << "a loop to start again";
    EXPECT_FALSE(window->tempoRow(1).loopKey().isEnabled()) << "deck B is empty";
}

// SHIFT and LOOP: a loop of the size's beats where the playhead is, nothing jumps. Again, the loop ends.
TEST_F(LoopFlow, ABeatLoopStartsAtThePlayheadWithoutAJump)
{
    ASSERT_TRUE(loads(0, plain));
    window->quantize().setOn(true);
    auto& row = window->tempoRow(0);
    player(0).setPosition(1.05); // 120 BPM from 0.5 s: the nearest beat is 1.0
    const auto seeks = player(0).seeks();
    window->shiftKey().state().toggle();
    window->refreshTransport();
    EXPECT_EQ(row.loopKey().getButtonText(), "BEATS");
    row.loopKey().onClick();
    ASSERT_TRUE(player(0).hasLoop());
    EXPECT_NEAR(player(0).getLoop().getStart(), 1.0, 1e-4);
    EXPECT_NEAR(player(0).getLoop().getEnd(), 3.0, 1e-4) << "4 beats";
    EXPECT_NEAR(player(0).getPosition(), 1.05, 1e-3);
    EXPECT_EQ(player(0).seeks(), seeks);
    EXPECT_FALSE(window->shiftKey().state().latched()) << "one press uses SHIFT up";
    EXPECT_EQ(row.loopKey().getButtonText(), "LOOP");
    EXPECT_TRUE(row.loopKey().getToggleState());
    EXPECT_TRUE(row.loopSizeKey().getToggleState()) << "as long as the size says";
    EXPECT_FALSE(window->hasUnsavedEdits()) << "a memory loop is not saved";
    EXPECT_TRUE(window->status().contains("1 BAR")) << window->status();
}

TEST_F(LoopFlow, WithoutQuantizeABeatLoopStartsExactlyAtThePlayhead)
{
    ASSERT_TRUE(loads(0, plain));
    window->quantize().setOn(false);
    player(0).setPosition(1.05);
    window->beatLoop(0);
    ASSERT_TRUE(player(0).hasLoop());
    EXPECT_NEAR(player(0).getLoop().getStart(), 1.05, 1e-3);
    EXPECT_NEAR(player(0).getLoop().getEnd(), 3.05, 1e-3);
}

// The nearest beat may lie ahead: the deck plays into the loop.
TEST_F(LoopFlow, ABeatLoopFromJustBeforeTheBeatIsPlayedInto)
{
    ASSERT_TRUE(loads(0, plain));
    window->quantize().setOn(true);
    player(0).setPosition(1.9);
    player(0).play();
    window->beatLoop(0);
    ASSERT_TRUE(player(0).hasLoop());
    EXPECT_NEAR(player(0).getLoop().getStart(), 2.0, 1e-4);
    EXPECT_NEAR(player(0).getPosition(), 1.9, 1e-3) << "no jump";
    const auto wraps = player(0).loopWraps();
    blocks(blocksFor(2.4));
    EXPECT_EQ(player(0).loopWraps(), wraps + 1);
    EXPECT_NEAR(player(0).getPosition(), 2.3, 0.02);
}

TEST_F(LoopFlow, TheSameLengthAgainEndsTheLoopAndAnotherResizesIt)
{
    ASSERT_TRUE(loads(0, plain));
    window->quantize().setOn(true);
    player(0).setPosition(1.0);
    window->beatLoop(0);
    ASSERT_TRUE(player(0).hasLoop());
    auto& row = window->tempoRow(0);
    row.loopSizeKey().onClick(); // 8
    EXPECT_EQ(row.loopSizeKey().getButtonText(), "8");
    EXPECT_EQ(window->tempoRow(1).loopSizeKey().getButtonText(), "8") << "both decks";
    EXPECT_NEAR(player(0).getLoop().getEnd(), 3.0, 1e-4) << "the size is the next loop's";
    EXPECT_FALSE(row.loopSizeKey().getToggleState());
    player(0).setPosition(2.5);
    window->beatLoop(0);
    EXPECT_NEAR(player(0).getLoop().getStart(), 1.0, 1e-4) << "from its in";
    EXPECT_NEAR(player(0).getLoop().getEnd(), 5.0, 1e-4);
    EXPECT_NEAR(player(0).getPosition(), 2.5, 1e-3);
    window->beatLoop(0);
    EXPECT_FALSE(player(0).hasLoop());
    EXPECT_FALSE(window->loops(0).running());
    EXPECT_NEAR(player(0).getPosition(), 2.5, 1e-3) << "the playhead goes on";
}

TEST_F(LoopFlow, ABeatLoopPastTheTracksEndIsRefused)
{
    ASSERT_TRUE(loads(0, plain));
    player(0).setPosition(5.0);
    window->beatLoop(0);
    EXPECT_FALSE(player(0).hasLoop());
    EXPECT_TRUE(window->status().contains("end")) << window->status();
}

TEST_F(LoopFlow, ShiftInAndOutHalveAndDoubleTheRunningLoopWithoutAJump)
{
    ASSERT_TRUE(loads(0, looped));
    window->hotCuePads(0).pressPad(1); // 0.75 to 1.75: two beats
    player(0).pause();
    player(0).setPosition(1.0);
    const auto seeks = player(0).seeks();
    auto& row = window->tempoRow(0);
    const auto shifted = [&](juce::TextButton& key) {
        window->shiftKey().state().toggle();
        key.onClick();
        EXPECT_FALSE(window->shiftKey().state().latched());
    };
    shifted(row.loopInKey());
    EXPECT_NEAR(player(0).getLoop().getEnd(), 1.25, 1e-3);
    EXPECT_FALSE(window->loops(0).markedIn()) << "SHIFT + IN marks no start";
    shifted(row.loopOutKey());
    shifted(row.loopOutKey());
    EXPECT_NEAR(player(0).getLoop().getEnd(), 2.75, 1e-3);
    EXPECT_NEAR(player(0).getLoop().getStart(), 0.75, 1e-3);
    EXPECT_NEAR(player(0).getPosition(), 1.0, 1e-3);
    EXPECT_EQ(player(0).seeks(), seeks);
    EXPECT_DOUBLE_EQ(window->loops(0).rangeOf(1)->out, 1.75) << "the pad's loop as saved";
    EXPECT_FALSE(window->hasUnsavedEdits());
    for (int i = 0; i < 6; ++i)
        window->scaleLoop(0, 0.5);
    EXPECT_NEAR(player(0).getLoop().getLength(), 0.125, 1e-3) << "a quarter beat is the shortest";
    EXPECT_TRUE(window->status().contains("1/4 BEAT")) << window->status();
    window->hotCuePads(0).pressPad(1);
    EXPECT_NEAR(player(0).getLoop().getEnd(), 1.75, 1e-3) << "the pad starts its own";
}

TEST_F(LoopFlow, HalvingWithNoLoopSaysSo)
{
    ASSERT_TRUE(loads(0, plain));
    window->scaleLoop(0, 0.5);
    EXPECT_FALSE(player(0).hasLoop());
    EXPECT_TRUE(window->status().contains("no loop runs")) << window->status();
}

// A playhead behind the shortened loop's end is folded into it by whole loops; no event of the way fires.
TEST_F(LoopFlow, HalvingARunningLoopFiresNoEventTwice)
{
    ASSERT_TRUE(loads(0, looped));
    window->quantize().setOn(true);
    player(0).setPosition(1.0); // on the shot at 1.0
    window->beatLoop(0);        // 1.0 to 3.0
    player(0).play();
    blocks(blocksFor(1.6)); // to 2.6: 0.6 behind the half's end
    const auto& motion = session().decks().deck(0).spatialPorts().motion();
    ASSERT_TRUE(motion.progress(0)) << "it fired";
    const auto before = motion.progress(0)->first;
    window->scaleLoop(0, 0.5);
    EXPECT_NEAR(player(0).getPosition(), 1.6, 0.02) << "its place in the beat";
    blocks(blocksFor(0.2));
    ASSERT_TRUE(motion.progress(0));
    EXPECT_GE(motion.progress(0)->first, before) << "not started again";
    blocks(blocksFor(0.4)); // over the seam at 2.0
    EXPECT_LE(motion.progress(0)->first, 2) << "the next pass starts it";
}

// The keyboard: L the beat loop, Alt with - and + half and double, for the selected deck; held, once.
TEST_F(LoopFlow, TheKeyboardLoopsHalvesAndDoubles)
{
    ASSERT_TRUE(loads(0, plain));
    ASSERT_TRUE(loads(1, plain));
    window->selectDeck(1);
    player(1).setPosition(1.0);
    const auto key = [](int code, juce::juce_wchar character, int modifiers = 0) {
        return juce::KeyPress(code, juce::ModifierKeys(modifiers), character);
    };
    const auto press = [&](const juce::KeyPress& pressed) {
        EXPECT_TRUE(window->keyPressedInContent(pressed));
        window->keysReleasedInContent();
    };
    constexpr auto alt = juce::ModifierKeys::altModifier;
    press(key('L', 'l'));
    ASSERT_TRUE(player(1).hasLoop());
    EXPECT_FALSE(player(0).hasLoop());
    press(key('-', '-', alt));
    EXPECT_NEAR(player(1).getLoop().getLength(), 1.0, 1e-3);
    press(key('+', '+', alt));
    EXPECT_NEAR(player(1).getLoop().getLength(), 2.0, 1e-3);
    press(key('=', '=', alt)); // where + needs Shift
    EXPECT_NEAR(player(1).getLoop().getLength(), 4.0, 1e-3);
    press(key(juce::KeyPress::numberPadSubtract, 0, alt));
    EXPECT_NEAR(player(1).getLoop().getLength(), 2.0, 1e-3);
    press(key('L', 'l'));
    EXPECT_FALSE(player(1).hasLoop()) << "the same length again ends it";
}

// The deck's strips draw its loops: the pad's in its colour, the running one marked; none before the loop exists.
TEST_F(LoopFlow, TheStripsShowThePadLoopsAndTheRunningOne)
{
    ASSERT_TRUE(loads(0, looped));
    window->refreshTransport();
    ASSERT_EQ(window->deckOverview(0).loopsShown().size(), 1u);
    EXPECT_FALSE(window->deckOverview(0).loopsShown()[0].running);
    window->hotCuePads(0).pressPad(1);
    for (const auto* loopsShown : {&window->deckOverview(0).loopsShown(), &window->dualStrip(0).loopsShown()})
    {
        ASSERT_EQ(loopsShown->size(), 1u);
        EXPECT_TRUE((*loopsShown)[0].running);
        EXPECT_EQ((*loopsShown)[0].colour, window->hotCues(0).colourOf(1));
        EXPECT_DOUBLE_EQ((*loopsShown)[0].in, 0.75);
    }
    window->pressLoop(0);
    EXPECT_FALSE(window->deckOverview(0).loopsShown()[0].running);
}

// The CUE key shows the CUE page for the selected deck's pads; an edit there is the deck's at once: its pads, its
// unsaved state, and a running loop moved in the player.
TEST_F(LoopFlow, TheCuePageEditsTheSelectedDecksPads)
{
    ASSERT_TRUE(loads(0, looped));
    window->tabBar().select(tabs::Sub::cue);
    auto& page = window->trackPages().cuePage();
    ASSERT_TRUE(page.isVisible() && window->trackPages().isVisible()) << "the CUE page is up";
    EXPECT_FALSE(window->trackPages().gridPage().isVisible());
    window->hotCuePads(0).pressPad(1); // B's loop runs
    ASSERT_TRUE(player(0).hasLoop());
    page.select(1);
    page.press(CuePage::Action::doubleLoop);
    EXPECT_NEAR(window->loops(0).rangeOf(1)->out, 2.75, 1e-9);
    EXPECT_NEAR(player(0).getLoop().getEnd(), 2.75, 1e-3) << "the running loop is the edited one";
    EXPECT_TRUE(window->hasUnsavedEdits());
    page.typeName(1, "Drop");
    EXPECT_EQ(window->hotCues(0).nameOf(1), "Drop");
    page.select(2);
    page.press(CuePage::Action::setAtPlayhead);
    EXPECT_TRUE(window->hotCuePads(0).padSet(2)) << "the pad shows the new cue";
    EXPECT_FALSE(window->status().isEmpty());
}

// Pictures for the smoke test and the report when A3TUNES_TEST_PICTURES names a folder: LIVE with a loop running
// (its PITCH tile lit) and the CUE page, at 1920x1080 and 1366x768. A3TUNES_TEST_SET_A (a COPY of a real set) takes
// the fixture's place.
TEST_F(LoopFlow, PicturesWhenAsked)
{
    const auto folder = juce::SystemStats::getEnvironmentVariable("A3TUNES_TEST_PICTURES", {});
    if (folder.isEmpty())
        GTEST_SKIP() << "A3TUNES_TEST_PICTURES is not set";
    const auto set = juce::File(juce::SystemStats::getEnvironmentVariable("A3TUNES_TEST_SET_A", looped.getFullPathName()));
    ASSERT_TRUE(loads(0, set));
    window->quantize().setOn(true);
    const auto length = player(0).getLength();
    for (int pad = 0; pad < 3; ++pad)
    {
        player(0).setPosition(length * (0.1 + 0.12 * pad));
        window->hotCuePads(0).pressPad(pad);
    }
    window->trackPages(); // the window's pages exist before the first picture
    const auto picture = [&](const juce::String& name) {
        auto* content = window->getContentComponent();
        const auto image = content->createComponentSnapshot(content->getLocalBounds());
        const auto out = juce::File(folder).getChildFile(name);
        out.deleteFile();
        juce::FileOutputStream stream(out);
        ASSERT_TRUE(stream.openedOk());
        EXPECT_TRUE(juce::PNGImageFormat().writeImageToStream(image, stream));
    };
    for (const auto size : {juce::Point<int>{1920, 1080}, juce::Point<int>{1366, 768}})
    {
        const auto tag = juce::String(size.x) + "x" + juce::String(size.y);
        window->setSize(size.x, size.y);
        window->tabBar().select(tabs::Tab::play);
        player(0).setPosition(length * 0.5);
        window->pressLoopIn(0);
        player(0).setPosition(length * 0.5 + 4.0);
        window->pressLoopOut(0);
        window->hotCuePads(0).pressPad(3); // stores the running loop on D
        window->refreshTransport();
        picture("loops-live-" + tag + ".png");
        window->shiftKey().state().toggle();
        window->refreshTransport();
        picture("loops-live-shift-" + tag + ".png");
        window->shiftKey().state().toggle();
        window->tabBar().select(tabs::Sub::cue);
        auto& page = window->trackPages().cuePage();
        page.select(0);
        page.typeName(0, "Intro");
        page.select(3);
        page.typeName(3, "Drop");
        page.pickColour(1);
        window->refreshTransport();
        picture("loops-cue-page-" + tag + ".png");
        window->hotCuePads(0).show(window->hotCues(0), true);
        window->pressLoop(0);
    }
}

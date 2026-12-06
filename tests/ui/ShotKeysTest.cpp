// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
// Tunes' shot keys (plan 11, Stage 7.3): presses go into the preview's shot engine (DeckMotion) and,
// with 3D REC armed, into the document as the deck records them (ShotRecorder). The first tests drive
// ShotKeys over a real DeckMotion and EventDocument; the rest go through the window, its engine
// rendering blocks as the JACK callback would.
#include "ui/EditorSession.h"
#include "ui/MainWindow.h"
#include "ui/ShotKeys.h"
#include "ui/DeckEngine.h"
#include "DeckPlay.h"
#include "ui/TransportBar.h"
#include "ui/WaveformStrip.h"
#include "MessagePump.h"
#include "TinyA3mkv.h"

#include <DeckMotion.h>
#include <EventDocument.h>
#include <EventPanel.h>

#include <gtest/gtest.h>

#include <cmath>
#include <memory>

namespace
{
// ShotKeys on a DeckMotion and a document of its own; the host's answers are plain fields.
struct KeysOnly : ::testing::Test
{
    std::unique_ptr<DeckMotion> motion = std::make_unique<DeckMotion>();
    EventDocument document{{}};
    int stem = 0;
    bool playing = false;
    double beat = 2.0;
    bool rec = true;
    bool typing = false;
    ShotKeys keys{host()};

    ShotKeys::Host host()
    {
        ShotKeys::Host h;
        h.motion = [this] { return motion.get(); };
        h.document = [this] { return &document; };
        h.stem = [this] { return stem; };
        h.playing = [this] { return playing; };
        h.beatNow = [this] { return beat; };
        h.recArmed = [this] { return rec; };
        h.typing = [this] { return typing; };
        return h;
    }

    // One audio block without a grid: an armed press starts at once (no bar to wait for).
    void step()
    {
        DeckSpatial::Controls settings, played;
        motionlite::Clock clock;
        clock.beat = std::nullopt;
        motion->advance(clock, 0.01, settings, played);
    }

    int shots() const { return (int)document.events().size(); }
};

juce::KeyPress shifted(char character)
{
    return juce::KeyPress(character, juce::ModifierKeys::shiftModifier, (juce::juce_wchar)character);
}

juce::KeyPress plain(char character)
{
    return juce::KeyPress(character, 0, (juce::juce_wchar)character);
}
} // namespace

TEST_F(KeysOnly, TheKeysAreTheDecksPads)
{
    keys.onStemKey = [this](int chosen) { stem = chosen; };
    rec = false;
    EXPECT_TRUE(keys.takeKey(plain('c')));
    step();
    EXPECT_EQ(motion->padState(0, motionlite::Shape::ping), motionlite::PadState::running) << "C: CROSS";
    EXPECT_TRUE(keys.takeKey(plain('2')));
    EXPECT_EQ(stem, 1) << "2: the second stem";
    EXPECT_TRUE(keys.takeKey(shifted('S')));
    step();
    EXPECT_EQ(motion->padState(1, motionlite::Shape::scat), motionlite::PadState::running) << "Shift+S: SCAT now";
    EXPECT_TRUE(keys.takeKey(plain('r')));
    EXPECT_TRUE(keys.takeKey(plain('o')));
    step();
    EXPECT_NE(motion->padState(1, motionlite::Shape::orbit), motionlite::PadState::idle) << "O: ORBIT";

    EXPECT_TRUE(keys.takeKey(plain('-')));
    EXPECT_DOUBLE_EQ(motion->lengthBars(1), 2.0) << "-: shorter";
    EXPECT_TRUE(keys.takeKey(shifted('+')));
    EXPECT_DOUBLE_EQ(motion->lengthBars(1), 4.0) << "+: longer";
    EXPECT_TRUE(keys.takeKey(juce::KeyPress(juce::KeyPress::leftKey)));
    EXPECT_TRUE(motion->reversed(1)) << "Left: reversed";
    EXPECT_TRUE(keys.takeKey(juce::KeyPress(juce::KeyPress::rightKey)));
    EXPECT_FALSE(motion->reversed(1)) << "Right: forward";
    EXPECT_TRUE(keys.takeKey(juce::KeyPress(juce::KeyPress::upKey)));
    EXPECT_DOUBLE_EQ(motion->speed(1), 2.0) << "Up: faster";
    EXPECT_TRUE(keys.takeKey(juce::KeyPress(juce::KeyPress::downKey)));
    EXPECT_DOUBLE_EQ(motion->speed(1), 1.0) << "Down: slower";

    EXPECT_FALSE(keys.takeKey(plain('x'))) << "no other letter is a shot key";
    EXPECT_FALSE(keys.takeKey(juce::KeyPress('o', juce::ModifierKeys::commandModifier, 'o'))) << "Ctrl+O is not O";
    EXPECT_EQ(ShotKeys::shapeName(motionlite::Shape::orbit), "O >");
    EXPECT_EQ(ShotKeys::shapeName(motionlite::Shape::orbit, true), "< O");
    EXPECT_EQ(ShotKeys::lengthName(1.0), "1 BAR");
    EXPECT_EQ(ShotKeys::speedName(0.5), juce::String::fromUTF8("x\xc2\xbd"));
}

TEST_F(KeysOnly, KeysIgnoredWhileTyping)
{
    typing = true;
    EXPECT_FALSE(keys.takeKey(plain('o'))) << "the text field gets it";
    EXPECT_FALSE(keys.takeKey(plain('-')));
    step();
    EXPECT_EQ(motion->stemState(0), motionlite::PadState::idle) << "nothing pressed";
    EXPECT_DOUBLE_EQ(motion->lengthBars(0), 4.0);
    EXPECT_EQ(shots(), 0) << "nothing placed";
    typing = false;
    EXPECT_TRUE(keys.takeKey(plain('o')));
    EXPECT_EQ(shots(), 1);
}

TEST_F(KeysOnly, FullListSaysListFull)
{
    std::vector<a3t::Event> full;
    for (int i = 0; i < a3t::maxEvents; ++i)
        full.push_back(tiny::shot(i % 4, 10.0 + i / 4));
    a3t::sortEvents(full);
    document = EventDocument(full);
    EXPECT_EQ(keys.press(motionlite::Shape::orbit, false), ShotKeys::Outcome::listFull);
    EXPECT_EQ(keys.note(), "LIST FULL");
    EXPECT_EQ(shots(), a3t::maxEvents);
}

TEST_F(KeysOnly, AFullQueueDropsPressesWithoutBlocking)
{
    // A burst with no audio block between (the keyboard's repeat, many keys): the shot engine's queue
    // takes 63, the rest are refused at once, and a refused press is not recorded.
    playing = true;
    int played = 0, recorded = 0, refused = 0;
    for (int i = 0; i < 100; ++i)
    {
        stem = i % 4;
        const auto outcome = keys.press((motionlite::Shape)((i / 4) % 4), false);
        played += outcome == ShotKeys::Outcome::played || outcome == ShotKeys::Outcome::slotTaken ? 1 : 0;
        recorded += outcome == ShotKeys::Outcome::recorded ? 1 : 0;
        refused += outcome == ShotKeys::Outcome::refused ? 1 : 0;
    }
    EXPECT_EQ(played + recorded, DeckMotion::queueCapacity);
    EXPECT_EQ(refused, 100 - DeckMotion::queueCapacity);
    EXPECT_EQ(shots(), recorded);
}

// Through the window: a fixture of 4 stems at 120 BPM, its first beat at 0.5 s; the engine prepared
// and its blocks rendered here.
namespace
{
constexpr int rate = 44100;
constexpr int blockSize = 256;

struct WindowKeys : ::testing::Test
{
    tiny::TempDir temp;
    std::unique_ptr<MainWindow> window;
    juce::AudioBuffer<float> buffer{2, blockSize};

    void open(bool grid = true, std::vector<a3t::Event> events = {})
    {
        tiny::Spec spec;
        spec.seconds = 9.0;
        spec.grid = grid;
        spec.events = std::move(events);
        const auto file = tiny::write(temp.dir, "keys", spec);
        window = std::make_unique<MainWindow>(juce::File(), temp.dir.getChildFile("index.json"));
        window->openFile(file);
        ASSERT_TRUE(uitest::pumpUntil([&] { return window->session().track() != nullptr && !window->session().loading(); }))
            << window->status();
        ASSERT_EQ(window->session().decks().spatialProblem(), juce::String()) << window->status();
        deckplay::prepare(window->session(), blockSize);
        ASSERT_TRUE(deckplay::ready(window->session()));
    }

    DeckTransport& engine() { return window->session().transport(); }
    DeckMotion& motion() { return engine().deck().spatialPorts().motion(); }
    EventDocument& document() { return *window->document(); }

    static juce::int64 frameOfBeat(double beat) { return (juce::int64)std::llround((0.5 + beat / 2.0) * rate); }

    void block() { window->session().decks().getNextAudioBlock(juce::AudioSourceChannelInfo(buffer)); }

    // Plays from where the playhead is until it reaches `beat`; `afterBlock` after each block.
    void playTo(double beat, const std::function<void()>& afterBlock = {})
    {
        if (!engine().playing())
            window->transport().pressPlayPause();
        while (engine().positionFrames() < frameOfBeat(beat))
        {
            block();
            if (afterBlock)
                afterBlock();
        }
    }

    void pause()
    {
        if (engine().playing())
            window->transport().pressPlayPause();
        block();
    }

    void seekTo(double beat) { engine().seekFrames(frameOfBeat(beat)); }

    bool key(const juce::KeyPress& press) { return window->keyPressedInContent(press); }

    void armRec()
    {
        if (!window->eventPanel().recArmed())
            ASSERT_TRUE(key(juce::KeyPress('r', juce::ModifierKeys::commandModifier, 'r')));
        ASSERT_TRUE(window->eventPanel().recArmed());
    }

    std::vector<a3t::Event> shots()
    {
        std::vector<a3t::Event> found;
        for (const auto& event : document().events())
            if (event.type == a3t::EventType::shot)
                found.push_back(event);
        return found;
    }

    int shownShots()
    {
        int count = 0;
        for (const auto& event : window->strip().shownEvents())
            count += event.type == a3t::EventType::shot ? 1 : 0;
        return count;
    }

    void TearDown() override
    {
        if (window != nullptr)
            engine().pause();
    }
};
} // namespace

TEST_F(WindowKeys, KeyPressWhilePlayingRecordsAtTheNextBar)
{
    open();
    armRec();
    playTo(1.5);
    EXPECT_TRUE(key(plain('o')));
    const auto recorded = shots();
    ASSERT_EQ(recorded.size(), 1u) << window->shotKeys().note();
    EXPECT_DOUBLE_EQ(recorded[0].beat, 4.0) << "where the live press starts: the next bar";
    EXPECT_EQ(recorded[0].shape, a3t::Shape::orbit);
    EXPECT_EQ(recorded[0].stem, 0);
    EXPECT_EQ(recorded[0].origin, a3t::Origin::hand);
    EXPECT_EQ(shownShots(), 1) << "the marker shows at once";
    EXPECT_TRUE(document().dirty());
}

TEST_F(WindowKeys, KeyPressWhilePausedRecordsAtThePlayhead)
{
    open();
    armRec();
    seekTo(2.3);
    pause();
    EXPECT_TRUE(key(plain('c')));
    auto recorded = shots();
    ASSERT_EQ(recorded.size(), 1u) << window->shotKeys().note();
    EXPECT_DOUBLE_EQ(recorded[0].beat, 2.0) << "QUANTIZE: the nearest beat";
    EXPECT_EQ(recorded[0].shape, a3t::Shape::ping);
    block();
    EXPECT_EQ(motion().stemState(0), motionlite::PadState::idle) << "paused, a press only places";

    window->shotKeys().setQuantize(false);
    EXPECT_TRUE(key(plain('s')));
    recorded = shots();
    ASSERT_EQ(recorded.size(), 2u);
    EXPECT_NEAR(recorded[1].beat, 2.3, 1e-6) << "free: the playhead's beat";
}

TEST_F(WindowKeys, OccupiedSlotSaysSlotTaken)
{
    open();
    armRec();
    seekTo(3.0);
    pause();
    EXPECT_TRUE(key(plain('o')));
    EXPECT_TRUE(window->shotKeys().note().isEmpty());
    EXPECT_TRUE(key(plain('r'))); // the same stem and beat: the deck's one slot
    EXPECT_EQ(window->shotKeys().note(), "SLOT TAKEN");
    EXPECT_EQ(shots().size(), 1u);
    EXPECT_TRUE(key(plain('2')));
    EXPECT_EQ(window->eventPanel().selectedStem(), 1);
    EXPECT_TRUE(key(plain('r'))); // another stem: its own slot
    EXPECT_EQ(shots().size(), 2u);
    EXPECT_TRUE(window->shotKeys().note().isEmpty()) << "the next press that goes through clears it";
}

TEST_F(WindowKeys, ShiftRecordsImmediately)
{
    open();
    armRec();
    playTo(1.3);
    EXPECT_TRUE(key(shifted('O')));
    block();
    EXPECT_EQ(motion().stemState(0), motionlite::PadState::running) << "SHIFT: it plays now";
    auto recorded = shots();
    ASSERT_EQ(recorded.size(), 1u);
    EXPECT_DOUBLE_EQ(recorded[0].beat, 1.0) << "the beat now, snapped by QUANTIZE";

    window->shotKeys().setQuantize(false);
    playTo(2.2);
    const auto beatNow = ((double)engine().positionFrames() / rate - 0.5) * 2.0;
    EXPECT_TRUE(key(plain('2')));
    EXPECT_TRUE(key(shifted('C')));
    recorded = shots();
    ASSERT_EQ(recorded.size(), 2u);
    EXPECT_NEAR(recorded[1].beat, beatNow, 1e-6) << "free: exactly where it was pressed";
}

TEST_F(WindowKeys, PressIsHeardAndRecordedOnce)
{
    open();
    armRec();
    EXPECT_TRUE(key(plain('-')));
    EXPECT_TRUE(key(plain('-')));
    EXPECT_DOUBLE_EQ(motion().lengthBars(0), 1.0);
    playTo(1.4);
    EXPECT_TRUE(key(plain('o')));
    int starts = 0;
    auto before = motion().stemState(0);
    playTo(13.0, [&] {
        const auto now = motion().stemState(0);
        starts += now == motionlite::PadState::running && before != motionlite::PadState::running ? 1 : 0;
        before = now;
    });
    EXPECT_EQ(starts, 1) << "the live press and its event are one shot";
    EXPECT_EQ(shots().size(), 1u);
}

TEST_F(WindowKeys, OneUndoStepPerPress)
{
    open(true, {tiny::shot(2, 6.0)});
    armRec();
    seekTo(1.0);
    pause();
    EXPECT_TRUE(key(plain('o')));
    EXPECT_TRUE(key(plain('2')));
    EXPECT_TRUE(key(plain('s')));
    seekTo(5.0);
    block();
    EXPECT_TRUE(key(plain('c')));
    ASSERT_EQ(shots().size(), 4u);

    const auto ctrlZ = juce::KeyPress('z', juce::ModifierKeys::commandModifier, 'z');
    EXPECT_TRUE(key(ctrlZ));
    EXPECT_EQ(shots().size(), 3u) << "one press, one step";
    EXPECT_EQ(shownShots(), 3);
    EXPECT_TRUE(key(ctrlZ));
    EXPECT_TRUE(key(ctrlZ));
    ASSERT_EQ(shots().size(), 1u);
    EXPECT_DOUBLE_EQ(shots()[0].beat, 6.0) << "the file's own shot stays";
    EXPECT_FALSE(document().canUndo());
    EXPECT_FALSE(document().dirty());
}

TEST_F(WindowKeys, NoGridSaysNoGrid)
{
    open(false);
    window->eventPanel().pressRec();
    EXPECT_FALSE(window->eventPanel().recArmed()) << "without a grid 3D REC stays dark";
    EXPECT_TRUE(key(plain('o')));
    EXPECT_EQ(window->shotKeys().note(), "NO GRID");
    EXPECT_TRUE(shots().empty());
    EXPECT_FALSE(document().dirty());
}

TEST_F(WindowKeys, RecDisarmedPlaysButDoesNotRecord)
{
    open();
    ASSERT_FALSE(window->eventPanel().recArmed());
    playTo(1.4);
    EXPECT_TRUE(key(plain('o')));
    block();
    EXPECT_EQ(motion().stemState(0), motionlite::PadState::armed) << "it waits for the bar, as on the deck";
    playTo(4.2);
    EXPECT_EQ(motion().stemState(0), motionlite::PadState::running);
    EXPECT_TRUE(shots().empty());
    EXPECT_FALSE(document().dirty());
}

TEST_F(WindowKeys, CtrlRArmsRecAndRFiresRise)
{
    open();
    const auto ctrlR = juce::KeyPress('r', juce::ModifierKeys::commandModifier, 'r');
    EXPECT_TRUE(key(ctrlR));
    EXPECT_TRUE(window->eventPanel().recArmed()) << "Ctrl+R: 3D REC (R alone is RISE now)";
    EXPECT_TRUE(key(ctrlR));
    EXPECT_FALSE(window->eventPanel().recArmed());
    playTo(1.0);
    EXPECT_TRUE(key(shifted('R')));
    block();
    EXPECT_EQ(motion().padState(0, motionlite::Shape::rise), motionlite::PadState::running);
    EXPECT_FALSE(window->eventPanel().recArmed()) << "R did not touch REC";
}

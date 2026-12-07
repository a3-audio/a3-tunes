// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "EventPanel.h"
#include "ui/DeckEngine.h"
#include "ui/EditorSession.h"
#include "ui/LoadedTrack.h"
#include "ui/MainWindow.h"
#include "ui/ShotKeys.h"
#include "ui/TabBar.h"
#include "ui/WaveformStrip.h"
#include "DeckPlay.h"
#include "MessagePump.h"
#include "TinyA3mkv.h"

#include <EventDocument.h>

#include <gtest/gtest.h>

#include <cmath>

// The editor sets 3D events as StemDeck's 3D editor does: a click on a stem's lane chooses the
// stem (and puts the playhead there), a press on a shot key (ORBIT, CROSS, RISE, SCAT) places that
// shot as an event at the playhead, on the nearest beat with QUANTIZE, with the stem's length. The
// strip shows it and Ctrl+S writes it into the file. Both decks' editors, the tiny fixture's grid:
// 120 BPM, first beat at 0.5 s.
namespace
{
constexpr int blockSize = 256;

struct EditorEvents : ::testing::Test
{
    tiny::TempDir temp;
    juce::File music = temp.dir.getChildFile("music");
    juce::File fileA, fileB;
    std::unique_ptr<MainWindow> window;

    EditorEvents()
    {
        music.createDirectory();
        tiny::Spec spec;
        spec.seconds = 12.0;
        spec.title = "A";
        fileA = tiny::write(music, "deck-a", spec);
        spec.title = "B";
        fileB = tiny::write(music, "deck-b", spec);
        window = std::make_unique<MainWindow>(music, temp.dir.getChildFile("library.json"));
        window->setSize(1440, 900);
        deckplay::prepare(session(), blockSize);
    }

    ~EditorEvents() override
    {
        for (int d = 0; d < DeckEngine::decks; ++d)
            player(d).pause();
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

    // A click on stem `stem`'s lane in the editor's strip, a quarter into the wave area.
    void clickLane(int stem)
    {
        auto& strip = window->strip();
        for (int row = 0; row < strip.rowCount(); ++row)
            if (row == stem)
            {
                const auto area = strip.rowArea(row).toFloat();
                strip.clickAt({area.getX() + area.getWidth() * 0.6f, area.getCentreY()});
                return;
            }
        ADD_FAILURE() << "no lane for stem " << stem;
    }

    // The playhead's beat, as the grid gives it: (seconds - 0.5) * 2.
    double playheadBeat(int deck) { return (player(deck).getPosition() - 0.5) * 2.0; }

    // A click on a shot key: a button's click arrives as a message, so the queue is pumped.
    void pressPad(motionlite::Shape shape)
    {
        window->shotKeys().pad(shape).triggerClick();
        uitest::pumpFor(50);
    }

    void editDeck(int deck)
    {
        window->tabBar().select(tabs::Tab::edit);
        window->selectDeck(deck);
    }
};
} // namespace

// The maintainer's path: the EDIT tab, a click on a stem's lane, CROSS. No 3D REC pressed first.
TEST_F(EditorEvents, ACrossPressOnTheChosenStemSetsAnEventAtThePlayhead)
{
    ASSERT_TRUE(loads(0, fileA));
    editDeck(0);
    player(0).setPosition(3.1);
    window->refreshTransport();
    clickLane(2);
    ASSERT_EQ(window->eventPanel().selectedStem(), 2) << "the click chose the stem";
    window->refreshTransport();
    const auto expectedBeat = std::round(playheadBeat(0)); // QUANTIZE is on: the nearest beat

    pressPad(motionlite::Shape::ping);

    ASSERT_NE(window->document(), nullptr);
    const auto& events = window->document()->events();
    ASSERT_EQ(events.size(), 1u) << "the press set one event; note: " << window->shotKeys().note();
    EXPECT_EQ(events[0].type, a3t::EventType::shot);
    EXPECT_EQ(events[0].shape, a3t::Shape::ping) << "CROSS";
    EXPECT_EQ(events[0].stem, 2);
    EXPECT_NEAR(events[0].beat, expectedBeat, 1e-9) << "at the playhead, on its beat";
    EXPECT_DOUBLE_EQ(events[0].bars, session().decks().deck(0).spatialPorts().motion().lengthBars(2))
        << "the stem's length, as the deck places it";
    EXPECT_FALSE(player(0).isPlaying()) << "a placing press plays nothing";
    EXPECT_EQ(window->strip().shownEvents().size(), 1u) << "the strip shows it";
    EXPECT_EQ(window->strip().selectedEvent(), 0) << "selected at once, as the deck selects a placed event";
}

// Deck B's editor sets into deck B's document only.
TEST_F(EditorEvents, DeckBsEditorSetsIntoDeckB)
{
    ASSERT_TRUE(loads(0, fileA));
    ASSERT_TRUE(loads(1, fileB));
    editDeck(1);
    player(1).setPosition(5.0);
    window->refreshTransport();
    clickLane(0);
    window->refreshTransport();
    const auto expectedBeat = std::round(playheadBeat(1));
    pressPad(motionlite::Shape::orbit);

    ASSERT_EQ(window->document()->events().size(), 1u) << window->shotKeys().note();
    EXPECT_EQ(window->document()->events()[0].shape, a3t::Shape::orbit);
    EXPECT_NEAR(window->document()->events()[0].beat, expectedBeat, 1e-9);
    window->selectDeck(0);
    EXPECT_TRUE(window->document()->events().empty()) << "deck A untouched";
}

// With 3D REC armed it places too (as the deck while it stands).
TEST_F(EditorEvents, WithRecArmedAStandingDeckPlacesAsWell)
{
    ASSERT_TRUE(loads(0, fileA));
    editDeck(0);
    player(0).setPosition(2.0);
    window->refreshTransport();
    clickLane(1);
    window->refreshTransport();
    window->eventPanel().pressRec();
    ASSERT_TRUE(window->eventPanel().recArmed());
    pressPad(motionlite::Shape::rise);
    ASSERT_EQ(window->document()->events().size(), 1u) << window->shotKeys().note();
    EXPECT_EQ(window->document()->events()[0].shape, a3t::Shape::rise);
}

// Ctrl+S writes the placed event into the file (the fixture is a copy in a temporary folder).
TEST_F(EditorEvents, CtrlSSavesThePlacedEvent)
{
    ASSERT_TRUE(loads(0, fileA));
    editDeck(0);
    player(0).setPosition(4.0);
    window->refreshTransport();
    clickLane(3);
    window->refreshTransport();
    pressPad(motionlite::Shape::scat);
    ASSERT_EQ(window->document()->events().size(), 1u) << window->shotKeys().note();
    const auto placed = window->document()->events()[0];
    ASSERT_TRUE(window->keyPressedInContent(juce::KeyPress('s', juce::ModifierKeys::commandModifier, 0)));
    const auto reread = loadTrack(fileA);
    ASSERT_NE(reread.track, nullptr);
    ASSERT_EQ(reread.track->events.size(), 1u);
    EXPECT_EQ(reread.track->events[0].shape, a3t::Shape::scat);
    EXPECT_EQ(reread.track->events[0].stem, 3);
    EXPECT_NEAR(reread.track->events[0].beat, placed.beat, 1e-9);
}


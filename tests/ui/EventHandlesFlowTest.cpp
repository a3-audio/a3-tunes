// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
// The handles on the EDIT lanes' blocks (maintainer, 2026-12-21), in the window: a drag of a block's body, start edge
// or end edge edits the event as the MOVE keys and LENGTH do, as one undo step; Escape drops it.
#include "EventDocument.h"
#include "ui/EventDrag.h"
#include "ui/MainWindow.h"
#include "ui/EditorSession.h"
#include "ui/TabBar.h"
#include "ui/WaveformStrip.h"
#include "MessagePump.h"
#include "TinyA3mkv.h"

#include <gtest/gtest.h>

namespace
{
double secondsOfBeat(double beat)
{
    return 0.5 + 0.5 * beat; // the tiny grid: 120 bpm, the first beat at 0.5 s
}

a3t::Event shotAt(double beat, a3t::Origin origin = a3t::Origin::hand)
{
    auto shot = tiny::shot(0, beat);
    shot.bars = 2.0; // 8 beats
    shot.origin = origin;
    return shot;
}

struct HandlesFlow : ::testing::Test
{
    tiny::TempDir temp;
    std::unique_ptr<MainWindow> window;

    void open(std::vector<a3t::Event> events)
    {
        window = std::make_unique<MainWindow>(temp.dir, temp.dir.getChildFile("state/library.json"));
        window->setSize(1920, 1080);
        window->tabBar().select(tabs::Tab::edit);
        tiny::Spec spec;
        spec.seconds = 20.0; // beats 0 .. 39
        spec.events = std::move(events);
        window->openFile(tiny::write(temp.dir, "handles", spec));
        ASSERT_TRUE(uitest::pumpUntil([&] { return window->session().track() != nullptr && !window->session().loading(); }));
        window->session().transport().seekFrames(juce::int64(44100 * 5.0)); // the view -3 .. 13 s: beats 0 .. 25
        window->refreshTransport();
        ASSERT_FALSE(strip().blockBounds(0).isEmpty());
    }

    WaveformStrip& strip() { return window->strip(); }
    EventDocument& document() { return *window->document(); }
    const a3t::Event& event(int index) { return document().events()[(size_t)index]; }
    float pxPerBeat() { return strip().xForSeconds(secondsOfBeat(1.0)) - strip().xForSeconds(secondsOfBeat(0.0)); }

    juce::Point<float> body(int index) { return strip().blockBounds(index).getCentre(); }
    juce::Point<float> startEdge(int index)
    {
        const auto block = strip().blockBounds(index);
        return {block.getX() + 1.0f, block.getCentreY()};
    }
    juce::Point<float> endEdge(int index)
    {
        const auto block = strip().blockBounds(index);
        return {block.getRight() - 1.0f, block.getCentreY()};
    }
    void drag(juce::Point<float> from, double beats)
    {
        strip().pressAt(from);
        const auto to = from.translated((float)(beats * pxPerBeat()), 0.0f);
        strip().dragTo(from.translated((float)(beats * 0.5 * pxPerBeat()), 0.0f)); // a step on the way
        strip().dragTo(to);
        strip().releaseAt(to);
    }
};
} // namespace

TEST_F(HandlesFlow, ABodyDragMovesTheShotAsOneUndoStepAndSaysWhereTo)
{
    open({shotAt(8.0)});
    ASSERT_FALSE(document().canUndo());
    drag(body(0), 3.0);
    ASSERT_EQ(document().events().size(), 1u);
    EXPECT_DOUBLE_EQ(event(0).beat, 11.0);
    EXPECT_DOUBLE_EQ(event(0).bars, 2.0);
    EXPECT_EQ(document().selected(), 0) << "the selection follows the block";
    EXPECT_EQ(strip().selectedEvent(), 0);
    EXPECT_DOUBLE_EQ(strip().shownEvents()[0].beat, 11.0) << "the strip shows the edit";
    EXPECT_TRUE(window->status().contains("Moved to bar 3.4")) << window->status();
    ASSERT_TRUE(document().undo());
    EXPECT_DOUBLE_EQ(event(0).beat, 8.0) << "one step: the steps on the way are not on the stack";
    EXPECT_FALSE(document().canUndo());
}

TEST_F(HandlesFlow, TheEndEdgeSetsTheLengthTheStartStays)
{
    open({shotAt(8.0)});
    drag(endEdge(0), 9.0);
    EXPECT_DOUBLE_EQ(event(0).beat, 8.0);
    EXPECT_DOUBLE_EQ(event(0).bars, 4.0);
    EXPECT_TRUE(window->status().contains("Length 4 bars")) << window->status();
}

TEST_F(HandlesFlow, TheStartEdgeMovesTheStartTheEndStaysInOneUndoStep)
{
    open({shotAt(8.0)});
    drag(startEdge(0), 6.0);
    ASSERT_EQ(document().events().size(), 1u);
    EXPECT_DOUBLE_EQ(event(0).beat, 14.0);
    EXPECT_DOUBLE_EQ(event(0).bars, 0.5) << "ends at 16 as before";
    ASSERT_TRUE(document().undo());
    EXPECT_DOUBLE_EQ(event(0).beat, 8.0);
    EXPECT_DOUBLE_EQ(event(0).bars, 2.0);
    EXPECT_FALSE(document().canUndo()) << "the move and the length: one step";
}

TEST_F(HandlesFlow, ADraggedRulesShotBecomesAHandOne)
{
    open({shotAt(8.0, a3t::Origin::prepared)});
    ASSERT_EQ(event(0).origin, a3t::Origin::prepared);
    drag(body(0), 1.0);
    EXPECT_EQ(event(0).origin, a3t::Origin::hand) << "as the MOVE keys make it";
}

TEST_F(HandlesFlow, ADragOntoAnotherShotsBeatIsRefusedAsTheMoveKeysAre)
{
    open({shotAt(8.0), shotAt(20.0)});
    drag(body(0), 12.0);
    EXPECT_DOUBLE_EQ(event(0).beat, 8.0) << "nothing moved";
    EXPECT_DOUBLE_EQ(event(1).beat, 20.0);
    EXPECT_FALSE(document().canUndo());
    EXPECT_DOUBLE_EQ(strip().shownEvents()[0].beat, 8.0) << "the block back where it was";
    EXPECT_FALSE(window->status().contains("Moved")) << window->status();
}

TEST_F(HandlesFlow, EscapeDropsTheDrag)
{
    open({shotAt(8.0)});
    const auto from = body(0);
    strip().pressAt(from);
    strip().dragTo(from.translated(4.0f * pxPerBeat(), 0.0f));
    EXPECT_TRUE(window->keyPressedInContent(juce::KeyPress(juce::KeyPress::escapeKey)));
    strip().releaseAt(from.translated(4.0f * pxPerBeat(), 0.0f));
    EXPECT_DOUBLE_EQ(event(0).beat, 8.0);
    EXPECT_FALSE(document().canUndo());
    EXPECT_DOUBLE_EQ(strip().shownEvents()[0].beat, 8.0);
}

TEST_F(HandlesFlow, ABodyDragStopsAtTheTracksEnd)
{
    open({shotAt(8.0)});
    drag(body(0), 100.0);
    EXPECT_DOUBLE_EQ(event(0).beat, 31.0) << "its 8 beats end on the track's last beat, 39";
}

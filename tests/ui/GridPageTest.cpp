// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
// The editor's GRID page: it paints the grid over the waveform and edits its track's BeatGridEdit.
#include "TrackPagesFixture.h"
#include "ui/GridPage.h"
#include "ui/Palette.h"

#include <gtest/gtest.h>

using namespace pagetest;

TEST(GridPage, PaintsTheGridOverTheWaveAndFramesTheZoom)
{
    Track t;
    TrackEdit edit(t.loaded->open.data);
    GridPage page;
    page.setLineHeight(line);
    page.setSize(width, height);
    page.setTrack(t.loaded, &edit);
    page.setPlayheadSeconds(4.0);
    const auto image = paint(page);

    const auto& view = page.view();
    ASSERT_FALSE(view.getBounds().isEmpty());
    const auto bars = view.barLinesShown();
    const auto beats = view.beatLinesShown();
    // 16 s around the playhead at 120 BPM: 8 bars, 24 other beats (the grid starts at 0.5 s; before it too).
    EXPECT_GE(bars.size(), 7u);
    EXPECT_GE(beats.size(), 3u * 7u);
    const auto barX = view.getX() + juce::roundToInt(bars[1]);
    EXPECT_TRUE(orangeIn(image, {barX - 2, view.getBottom() - 12, 5, 8})) << "a bar line in the selection's colour";
    const auto frame = page.zoomFrame();
    EXPECT_FALSE(frame.isEmpty());
    EXPECT_TRUE(page.overview().getBounds().contains(frame.getCentre()));
    EXPECT_EQ(page.tempoText(), "120.00 BPM, constant");
    EXPECT_EQ(page.firstBeatText(), "0.500 s");
    EXPECT_EQ(page.stateText(), "as analysed");
    EXPECT_GT(uitest::pixelsUnlike(image, view.getBounds(), palette::background), view.getWidth() * 10)
        << "the waveform under the lines";
}

TEST(GridPage, KeysEditTheGridAsOneUndoStepEach)
{
    Track t;
    TrackEdit edit(t.loaded->open.data);
    GridPage page;
    page.setLineHeight(line);
    page.setSize(width, height);
    page.setTrack(t.loaded, &edit);
    int told = 0;
    page.onGridEdited = [&told] { ++told; };

    EXPECT_FALSE(page.key(GridPage::Action::undo).isEnabled());
    page.press(GridPage::Action::beatLater);
    EXPECT_NEAR(edit.grid().grid()->firstBeat, 1.0, 1e-9);
    EXPECT_EQ(told, 1);
    EXPECT_EQ(page.stateText(), "corrected by hand, not saved");
    EXPECT_TRUE(page.key(GridPage::Action::undo).isEnabled());
    page.press(GridPage::Action::doubleBpm);
    EXPECT_DOUBLE_EQ(edit.grid().grid()->bpm, 240.0);
    EXPECT_EQ(page.bpmField().getText(), "240.00");
    page.typeBpm("126.5");
    EXPECT_DOUBLE_EQ(edit.grid().grid()->bpm, 126.5);
    page.setPlayheadSeconds(3.3);
    page.press(GridPage::Action::setOne);
    const auto bar = 4 * 60.0 / 126.5;
    EXPECT_NEAR(std::remainder(edit.grid().grid()->firstBeat - 3.3, bar), 0.0, 1e-6) << "a bar's one at the playhead";
    page.press(GridPage::Action::undo);
    page.press(GridPage::Action::undo);
    page.press(GridPage::Action::undo);
    page.press(GridPage::Action::undo);
    EXPECT_FALSE(edit.dirty());
    EXPECT_EQ(told, 8);

    page.tapAt(10.0);
    page.tapAt(10.48);
    page.tapAt(10.96);
    EXPECT_NEAR(edit.grid().grid()->bpm, 125.0, 1e-9);
    EXPECT_EQ(told, 9) << "the third tap gives the same tempo: no change";
    page.press(GridPage::Action::undo);
    EXPECT_FALSE(edit.dirty()) << "a run of taps is one step";
}

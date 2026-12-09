// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
// A deck's stem controls in its lanes: the pot, M and S per stem, writing the desk's own values.
#include "ui/StemLanes.h"
#include "MessagePump.h"

#include <gtest/gtest.h>

using Rect = juce::Rectangle<int>;

// A tall lane (DECKS at 1080p: about 70 x 125) stacks the pot over M and S; a short one (SPLIT at
// 1366x768: about 66 x 28) puts the three side by side. Nothing overlaps, everything is in the row.
TEST(StemLanes, ATallLaneStacksAShortOneLinesUp)
{
    for (const auto row : {Rect(0, 0, 70, 125), Rect(10, 40, 96, 130), Rect(0, 0, 66, 28), Rect(0, 0, 91, 52)})
    {
        const auto parts = stemlanes::partsOf(row);
        const bool tall = row.getHeight() >= row.getWidth();
        EXPECT_EQ(parts.stacked, tall) << row.toString();
        for (const auto& part : {parts.pot, parts.mute, parts.solo})
        {
            EXPECT_FALSE(part.isEmpty()) << row.toString();
            EXPECT_TRUE(row.contains(part)) << row.toString();
        }
        EXPECT_FALSE(parts.pot.intersects(parts.mute));
        EXPECT_FALSE(parts.pot.intersects(parts.solo));
        EXPECT_FALSE(parts.mute.intersects(parts.solo));
        EXPECT_EQ(parts.pot.getWidth(), parts.pot.getHeight()) << "a round knob";
        EXPECT_LE(parts.mute.getRight(), parts.solo.getX()) << "M left of S";
        if (parts.stacked)
            EXPECT_LE(parts.pot.getBottom(), parts.mute.getY()) << "the pot over the keys";
        else
            EXPECT_LE(parts.pot.getRight(), parts.mute.getX()) << "pot, M, S in a row";
    }
}

TEST(StemLanes, TheRowsAreTheLanesOrTheAreaSplitAlike)
{
    const Rect area(0, 0, 80, 400);
    const std::vector<Rect> lanes{{0, 40, 80, 90}, {0, 130, 80, 90}, {0, 220, 80, 90}, {0, 310, 80, 90}};
    EXPECT_EQ(stemlanes::rowsFor(area, lanes, 4), lanes) << "one per stem: the strip's own rows";
    const std::vector<Rect> two{{0, 40, 80, 180}, {0, 220, 80, 180}};
    EXPECT_EQ(stemlanes::rowsFor(area, two, 4), two) << "a track of two stems: two rows";
    const auto even = stemlanes::rowsFor(area, {}, 4); // no track, or an original: no lanes of stems
    ASSERT_EQ(even.size(), 4u);
    for (int s = 0; s < 4; ++s)
        EXPECT_EQ(even[(size_t)s], Rect(0, 100 * s, 80, 100));
}

// A track of two stems has two lanes: the controls of stems 3 and 4 are not shown.
TEST(StemLanes, OnlyTheTracksStemsHaveControls)
{
    Mixer mixer;
    StemLanes lanes(mixer, 0);
    lanes.setSize(80, 400);
    lanes.setLaneRows({{0, 40, 80, 180}, {0, 220, 80, 180}});
    for (int s = 0; s < Mixer::stems; ++s)
    {
        EXPECT_EQ(lanes.pot(s).isVisible(), s < 2) << s;
        EXPECT_EQ(lanes.soloKey(s).isVisible(), s < 2) << s;
    }
    lanes.setLaneRows({});
    EXPECT_TRUE(lanes.pot(3).isVisible()) << "no lanes: all four, alike";
}

TEST(StemLanes, ThePotsMutesAndSolosWriteTheDesk)
{
    Mixer mixer;
    mixer.stemFader(1, 2).store(0.4f);
    StemLanes lanes(mixer, 1);
    lanes.setSize(80, 400);
    EXPECT_FLOAT_EQ((float)lanes.pot(2).getValue(), 0.4f) << "the desk's value at start";
    lanes.pot(3).setValue(0.2, juce::sendNotificationSync);
    EXPECT_FLOAT_EQ(mixer.stemFader(1, 3).load(), 0.2f);
    EXPECT_FLOAT_EQ(mixer.stemFader(0, 3).load(), 1.0f) << "deck A's untouched";

    lanes.muteKey(1).triggerClick(); // a click is posted: the message loop delivers it
    lanes.soloKey(0).triggerClick();
    uitest::pumpFor(20);
    EXPECT_TRUE(mixer.stemMute(1, 1).load());
    EXPECT_TRUE(mixer.stemSolo(1, 0).load());
    EXPECT_FALSE(mixer.stemMute(0, 1).load());
    EXPECT_FALSE(mixer.stemSolo(0, 0).load());
    lanes.soloKey(0).triggerClick();
    uitest::pumpFor(20);
    EXPECT_FALSE(mixer.stemSolo(1, 0).load()) << "a second press lets go";
}

TEST(StemLanes, ADoubleClickReturnsAPotToUnity)
{
    Mixer mixer;
    mixer.stemFader(0, 1).store(0.3f); // even when it stood elsewhere when the lanes were made
    StemLanes lanes(mixer, 0);
    for (int s = 0; s < Mixer::stems; ++s)
    {
        EXPECT_TRUE(lanes.pot(s).isDoubleClickReturnEnabled());
        EXPECT_DOUBLE_EQ(lanes.pot(s).getDoubleClickReturnValue(), 1.0);
    }
}

TEST(StemLanes, ARefreshShowsWhatTheDeskHolds)
{
    Mixer mixer;
    StemLanes lanes(mixer, 0);
    mixer.stemMute(0, 2).store(true);
    mixer.stemSolo(0, 3).store(true);
    mixer.stemFader(0, 0).store(0.6f);
    lanes.refresh();
    EXPECT_TRUE(lanes.muteKey(2).getToggleState());
    EXPECT_TRUE(lanes.soloKey(3).getToggleState());
    EXPECT_FLOAT_EQ((float)lanes.pot(0).getValue(), 0.6f);
}

// The controls stand beside the lanes they act on.
TEST(StemLanes, EachRowStandsBesideItsLane)
{
    Mixer mixer;
    StemLanes lanes(mixer, 0);
    lanes.setSize(80, 400);
    lanes.setLaneRows({{0, 40, 80, 90}, {0, 130, 80, 90}, {0, 220, 80, 90}, {0, 310, 80, 90}});
    for (int s = 0; s < Mixer::stems; ++s)
    {
        const Rect lane(0, 40 + 90 * s, 80, 90);
        EXPECT_TRUE(lane.contains(lanes.pot(s).getBounds())) << s;
        EXPECT_TRUE(lane.contains(lanes.muteKey(s).getBounds())) << s;
        EXPECT_TRUE(lane.contains(lanes.soloKey(s).getBounds())) << s;
    }
}

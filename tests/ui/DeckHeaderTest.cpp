// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "ui/DeckHeader.h"

#include <gtest/gtest.h>

TEST(DeckHeader, ShowsWhatItIsTold)
{
    DeckHeader header("A");
    header.setSize(700, 40);
    EXPECT_EQ(header.letterText(), "A");
    EXPECT_EQ(header.titleText(), "empty");
    EXPECT_EQ(header.timeText(), "-");
    EXPECT_FALSE(header.keysEnabled()) << "nothing to play";

    DeckHeader::Shown shown;
    shown.loaded = true;
    shown.title = "Song";
    shown.seconds = 65.43;
    shown.lengthSeconds = 300.0;
    shown.playing = true;
    shown.bpm = 124.0;
    header.show(shown);
    EXPECT_EQ(header.titleText(), "Song");
    EXPECT_EQ(header.timeText(), "1:05.4 / 5:00.0");
    EXPECT_EQ(header.tempoText(), "124.0 BPM");
    EXPECT_EQ(header.playText(), "PAUSE");
    EXPECT_TRUE(header.keysEnabled());

    shown.bpm.reset();
    shown.playing = false;
    header.show(shown);
    EXPECT_EQ(header.tempoText(), "-") << "no grid, no tempo";
    EXPECT_EQ(header.playText(), "PLAY");
}

TEST(DeckHeader, KeysAndClicksSayWhatWasPressed)
{
    DeckHeader header("B");
    header.setSize(700, 40);
    int plays = 0, cues = 0, selects = 0;
    header.onPlay = [&] { ++plays; };
    header.onCue = [&] { ++cues; };
    header.onSelect = [&] { ++selects; };
    header.pressPlay();
    header.pressCue();
    header.pressSelect();
    EXPECT_EQ(plays, 1);
    EXPECT_EQ(cues, 1);
    EXPECT_EQ(selects, 1);

    // A click on the title (not a key) selects the deck; one on a key is that key.
    header.clickAt({header.getWidth() * 0.3f, header.getHeight() * 0.5f});
    EXPECT_EQ(selects, 2);
    header.clickAt(header.playArea().getCentre().toFloat());
    EXPECT_EQ(plays, 2);
    EXPECT_EQ(selects, 2) << "a key press does not also select";
}

TEST(DeckHeader, TheSelectedOneIsMarked)
{
    DeckHeader header("A");
    EXPECT_FALSE(header.selected());
    header.setSelected(true);
    EXPECT_TRUE(header.selected());
}

TEST(DeckHeader, TheClockIsMinutesSecondsTenths)
{
    EXPECT_EQ(DeckHeader::clock(0.0), "0:00.0");
    EXPECT_EQ(DeckHeader::clock(9.96), "0:09.9");
    EXPECT_EQ(DeckHeader::clock(600.0), "10:00.0");
    EXPECT_EQ(DeckHeader::clock(-1.0), "0:00.0");
}

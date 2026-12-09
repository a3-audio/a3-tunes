// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "ui/TempoModel.h"

#include <gtest/gtest.h>

// The ranges a DJ picks from (decided 2026-12-09): ±8, ±16, ±50 %, ±8 at first; the key cycles them.
TEST(TempoModel, TheRangesAreEightSixteenAndFiftyAndTheKeyCyclesThem)
{
    EXPECT_EQ(tempo::percent(tempo::Range::narrow), 8);
    EXPECT_EQ(tempo::percent(tempo::Range::middle), 16);
    EXPECT_EQ(tempo::percent(tempo::Range::wide), 50);
    EXPECT_EQ(tempo::defaultRange, tempo::Range::narrow);
    EXPECT_EQ(tempo::next(tempo::Range::narrow), tempo::Range::middle);
    EXPECT_EQ(tempo::next(tempo::Range::middle), tempo::Range::wide);
    EXPECT_EQ(tempo::next(tempo::Range::wide), tempo::Range::narrow);
    EXPECT_EQ(tempo::rangeWord(tempo::Range::narrow), juce::String::fromUTF8("\xc2\xb1") + "8%");
    EXPECT_EQ(tempo::rangeWord(tempo::Range::wide), juce::String::fromUTF8("\xc2\xb1") + "50%");
    for (const auto range : {tempo::Range::narrow, tempo::Range::middle, tempo::Range::wide})
        EXPECT_EQ(tempo::rangeOf(tempo::percent(range)), range);
    EXPECT_FALSE(tempo::rangeOf(10).has_value());
    EXPECT_FALSE(tempo::rangeOf(0).has_value());
}

// The fader: 0 % at the middle, its ends the range's edges; right is faster.
TEST(TempoModel, TheFaderIsZeroAtTheMiddleAndTheRangeAtItsEnds)
{
    TempoModel model;
    EXPECT_DOUBLE_EQ(model.ratio(), 1.0) << "a new deck starts at 0 %";
    EXPECT_DOUBLE_EQ(model.position(), 0.0);
    model.setPosition(1.0);
    EXPECT_DOUBLE_EQ(model.ratio(), 1.08);
    model.setPosition(-1.0);
    EXPECT_DOUBLE_EQ(model.ratio(), 0.92);
    model.setPosition(0.5);
    EXPECT_DOUBLE_EQ(model.ratio(), 1.04);
    model.setPosition(3.0);
    EXPECT_DOUBLE_EQ(model.ratio(), 1.08) << "past the end is the end";
    model.setRange(tempo::Range::wide);
    model.setPosition(-1.0);
    EXPECT_DOUBLE_EQ(model.ratio(), 0.5);
    model.setRatio(0.75);
    EXPECT_DOUBLE_EQ(model.position(), -0.5);
}

// RESET (and the fader's double click) returns to 0 %.
TEST(TempoModel, ResetReturnsToZero)
{
    TempoModel model;
    model.setPosition(0.7);
    model.reset();
    EXPECT_DOUBLE_EQ(model.ratio(), 1.0);
    EXPECT_DOUBLE_EQ(model.position(), 0.0);
}

// Another range keeps the tempo playing (no jump mid-set); the fader moves to where that tempo is. A
// tempo outside the narrower range (one SYNC left, or a wide one narrowed) is kept too: the fader stands
// at its end until it is moved.
TEST(TempoModel, AnotherRangeKeepsTheTempo)
{
    TempoModel model;
    model.setPosition(0.5); // +4 %
    model.setRange(tempo::Range::middle);
    EXPECT_DOUBLE_EQ(model.ratio(), 1.04);
    EXPECT_DOUBLE_EQ(model.position(), 0.25);
    model.setRange(tempo::Range::wide);
    model.setPosition(0.4); // +20 %
    model.setRange(tempo::Range::narrow);
    EXPECT_DOUBLE_EQ(model.ratio(), 1.2) << "kept, not clamped";
    EXPECT_DOUBLE_EQ(model.position(), 1.0) << "the fader at its end";
    model.setRatio(0.7);
    EXPECT_DOUBLE_EQ(model.position(), -1.0);
    model.setPosition(0.0);
    EXPECT_DOUBLE_EQ(model.ratio(), 1.0) << "a move takes the fader's tempo";
}

// The readout: the grid's BPM times the tempo, one decimal; "--" without a grid (the fader still works,
// as a plain playback rate). The percentage with its sign, one decimal; never "-0.0%".
TEST(TempoModel, TheReadoutIsTheGridsBpmTimesTheTempoAndThePercentage)
{
    EXPECT_EQ(tempo::bpmText(128.0, 1.025), "131.2");
    EXPECT_EQ(tempo::bpmText(128.0, 1.0), "128.0");
    EXPECT_EQ(tempo::bpmText(174.0, 0.92), "160.1");
    EXPECT_EQ(tempo::bpmText(std::nullopt, 1.04), "--");
    EXPECT_EQ(tempo::bpmText(0.0, 1.04), "--") << "a grid without a tempo is none";
    EXPECT_EQ(tempo::percentText(1.025), "+2.5%");
    EXPECT_EQ(tempo::percentText(1.0), "0.0%");
    EXPECT_EQ(tempo::percentText(0.9999), "0.0%");
    EXPECT_EQ(tempo::percentText(1.0001), "0.0%");
    EXPECT_EQ(tempo::percentText(0.92), "-8.0%");
    EXPECT_EQ(tempo::percentText(1.5), "+50.0%");
}

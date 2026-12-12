// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
// QUANTIZE and SNAP as one switch with one resolution (decided 2026-12-12): what each reader gets from it.
#include "ui/Quantize.h"

#include <gtest/gtest.h>

TEST(Quantize, StartsOnAtASixteenth)
{
    Quantize quantize;
    EXPECT_TRUE(quantize.on()) << "the deck's default";
    EXPECT_DOUBLE_EQ(quantize.step(), 0.25) << "1/16 in beats";
    EXPECT_EQ(Quantize::stepName(quantize.step()), "1/16");
}

TEST(Quantize, OffSetsEveryReaderFree)
{
    Quantize quantize;
    EXPECT_TRUE(quantize.shotsOnBeat());
    EXPECT_EQ(quantize.pathSnap(), std::optional<double>(0.25));
    quantize.toggle();
    EXPECT_FALSE(quantize.on());
    EXPECT_FALSE(quantize.shotsOnBeat()) << "shots and hot cues free";
    EXPECT_EQ(quantize.pathSnap(), std::nullopt) << "recorded paths free";
}

TEST(Quantize, OnlyTheOfferedStepsAreTaken)
{
    Quantize quantize;
    EXPECT_EQ(Quantize::steps(), (std::vector<double>{1.0, 0.5, 0.25})) << "1/4, 1/8, 1/16";
    EXPECT_TRUE(quantize.setStep(0.5));
    EXPECT_DOUBLE_EQ(quantize.step(), 0.5);
    EXPECT_EQ(quantize.pathSnap(), std::optional<double>(0.5));
    EXPECT_FALSE(quantize.setStep(0.3)) << "not a choice";
    EXPECT_DOUBLE_EQ(quantize.step(), 0.5) << "unchanged";
}

TEST(Quantize, APlacedEventLandsOnTheBeatOnlyWhileOn)
{
    Quantize quantize;
    EXPECT_DOUBLE_EQ(quantize.placeBeat(4.4), 4.0) << "on: the nearest beat";
    EXPECT_DOUBLE_EQ(quantize.placeBeat(-0.4), 0.0) << "never before the first";
    quantize.setOn(false);
    EXPECT_DOUBLE_EQ(quantize.placeBeat(4.4), 4.4) << "off: where the playhead is";
    EXPECT_DOUBLE_EQ(quantize.placeBeat(-0.4), 0.0);
}

TEST(Quantize, EveryChangeIsHeardOnce)
{
    struct Counter : Quantize::Listener
    {
        int heard = 0;
        void quantizeChanged() override { ++heard; }
    } counter;
    Quantize quantize;
    quantize.addListener(&counter);
    auto& heard = counter.heard;
    quantize.setOn(true); // already on
    quantize.setStep(0.25); // already 1/16
    EXPECT_EQ(heard, 0) << "no change, nothing heard";
    quantize.toggle();
    quantize.setStep(1.0);
    EXPECT_EQ(heard, 2);
    quantize.removeListener(&counter);
    quantize.toggle();
    EXPECT_EQ(heard, 2) << "removed: not heard";
}

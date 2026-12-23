// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "ui/MeterHold.h"

#include <gtest/gtest.h>

TEST(PeakHold, HoldsTheHighestPeakForItsTimeAndNoLonger)
{
    PeakHold hold;
    EXPECT_EQ(hold.at(0.0), 0.0f) << "nothing played";
    hold.take(0.5f, 10.0);
    hold.take(0.2f, 10.5);
    EXPECT_FLOAT_EQ(hold.at(10.5), 0.5f);
    EXPECT_FLOAT_EQ(hold.at(10.0 + PeakHold::seconds - 0.01), 0.5f);
    EXPECT_EQ(hold.at(10.0 + PeakHold::seconds + 0.01), 0.0f);
}

TEST(PeakHold, AHigherPeakTakesOverAndAnEqualOneRenewsTheTime)
{
    PeakHold hold;
    hold.take(0.5f, 0.0);
    hold.take(0.8f, 1.0);
    EXPECT_FLOAT_EQ(hold.at(1.0), 0.8f);
    hold.take(0.8f, 2.0);
    EXPECT_FLOAT_EQ(hold.at(2.0 + PeakHold::seconds - 0.01), 0.8f);
}

TEST(PeakHold, AfterItsTimeTheNextPeakIsHeldEvenIfLower)
{
    PeakHold hold;
    hold.take(0.8f, 0.0);
    hold.take(0.3f, PeakHold::seconds + 0.1);
    EXPECT_FLOAT_EQ(hold.at(PeakHold::seconds + 0.2), 0.3f);
}

TEST(ClipLamp, LightsAtFullScaleForTwoSeconds)
{
    ClipLamp lamp;
    EXPECT_FALSE(lamp.isOn(0.0)) << "dark at the start";
    lamp.take(0.99f, 5.0);
    EXPECT_FALSE(lamp.isOn(5.0));
    lamp.take(1.0f, 6.0);
    EXPECT_TRUE(lamp.isOn(6.0));
    lamp.take(0.1f, 7.0);
    EXPECT_TRUE(lamp.isOn(7.9));
    EXPECT_FALSE(lamp.isOn(8.1));
}

TEST(ClipLamp, AnotherClipStartsTheTimeAgain)
{
    ClipLamp lamp;
    lamp.take(1.2f, 0.0);
    lamp.take(1.2f, 1.5);
    EXPECT_TRUE(lamp.isOn(3.4));
    EXPECT_FALSE(lamp.isOn(3.6));
}

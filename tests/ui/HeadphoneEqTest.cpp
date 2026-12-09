// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "ui/HeadphoneEq.h"

#include <gtest/gtest.h>

// IEM BinauralDecoder's headphone curves, in its order and with its names (headphoneEQs), which is
// what A3 Core's config stores too ("phonesHeadphoneEq"); the names shown are spelled for people.
TEST(HeadphoneEq, TheCurvesAreIemsTwentyThreeInItsOrder)
{
    const auto& models = headphoneeq::models();
    ASSERT_EQ(models.size(), 23u);
    EXPECT_EQ(models.front().iemName, "AKG-K141MK2");
    EXPECT_EQ(models.front().shown, "AKG K141 MK2");
    EXPECT_EQ(models[12].iemName, "Beyerdynamic-DT770PRO-250Ohms");
    EXPECT_EQ(models[12].shown, juce::String(juce::CharPointer_UTF8("Beyerdynamic DT770 PRO 250 \xce\xa9")));
    EXPECT_EQ(models.back().iemName, "SHURE-SRH940");
    EXPECT_EQ(models.back().shown, "Shure SRH940");
    for (const auto& model : models)
        EXPECT_TRUE(headphoneeq::known(model.iemName)) << model.iemName;
}

TEST(HeadphoneEq, NoneAndUnknownNamesAreNoCurve)
{
    EXPECT_FALSE(headphoneeq::known(""));
    EXPECT_FALSE(headphoneeq::known("off"));
    EXPECT_FALSE(headphoneeq::known("akg-k141mk2")) << "IEM's names, exactly";
    EXPECT_EQ(headphoneeq::shownName(""), "None");
    EXPECT_EQ(headphoneeq::shownName("Sennheiser-HD650"), "Sennheiser HD650");
}

// The IEM resource a curve's impulse response is compiled into: its name without dashes, "_wav".
TEST(HeadphoneEq, TheResourceNameIsIems)
{
    EXPECT_EQ(headphoneeq::resourceName("AKG-K1000-Closed"), "AKGK1000Closed_wav");
    EXPECT_EQ(headphoneeq::resourceName("SHURE-SRH940"), "SHURESRH940_wav");
}

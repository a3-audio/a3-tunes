// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
// The header's QUANTIZE key and its resolution: they set the window's one Quantize and show it.
#include "ui/QuantizeKeys.h"
#include "MessagePump.h"

#include <gtest/gtest.h>

TEST(QuantizeKeys, TheKeySwitchesTheModelAndIsLitWhileOn)
{
    Quantize quantize;
    QuantizeKeys keys(quantize);
    keys.setSize(160, 38);
    EXPECT_EQ(keys.key().getButtonText(), "QUANTIZE");
    EXPECT_TRUE(keys.key().getToggleState()) << "on at the start";
    keys.key().triggerClick();
    uitest::pumpFor(20);
    EXPECT_FALSE(quantize.on());
    EXPECT_FALSE(keys.key().getToggleState());
}

TEST(QuantizeKeys, TheResolutionOffersTheStepsAndSetsTheModel)
{
    Quantize quantize;
    QuantizeKeys keys(quantize);
    keys.setSize(160, 38);
    auto& box = keys.resolution();
    ASSERT_EQ(box.getNumItems(), 3);
    EXPECT_EQ(box.getItemText(0), "1/4");
    EXPECT_EQ(box.getItemText(2), "1/16");
    EXPECT_EQ(box.getText(), "1/16");
    box.setSelectedItemIndex(1, juce::sendNotificationSync); // 1/8
    EXPECT_DOUBLE_EQ(quantize.step(), 0.5);
}

TEST(QuantizeKeys, AChangeElsewhereIsShown)
{
    Quantize quantize;
    QuantizeKeys keys(quantize);
    quantize.setOn(false);
    quantize.setStep(1.0);
    EXPECT_FALSE(keys.key().getToggleState());
    EXPECT_EQ(keys.resolution().getText(), "1/4");
}

TEST(QuantizeKeys, TheKeyIsWiderThanTheResolutionAndBothFillTheRow)
{
    Quantize quantize;
    QuantizeKeys keys(quantize);
    keys.setSize(QuantizeKeys::widthFor(38), 38);
    const auto key = keys.key().getBounds();
    const auto box = keys.resolution().getBounds();
    EXPECT_EQ(key.getHeight(), 38);
    EXPECT_EQ(box.getHeight(), 38);
    EXPECT_LT(key.getRight(), box.getX()) << "the key, then a gap, then the resolution";
    EXPECT_GT(key.getWidth(), box.getWidth());
    EXPECT_EQ(box.getRight(), keys.getWidth());
}

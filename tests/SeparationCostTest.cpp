// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "SeparationCost.h"

#include <gtest/gtest.h>

namespace
{
ModelSetInfo space4()
{
    ModelSetInfo set;
    set.name = "space4";
    set.checkpointRuns = 3;
    return set;
}

const CostHint unmeasuredHint{0.3, false};
} // namespace

TEST(SeparationCost, NoneGivesGpuTimeAndNoMoney)
{
    const auto cost = estimateServiceCost(240, space4(), unmeasuredHint, CostModel{});
    ASSERT_TRUE(cost.has_value());
    EXPECT_DOUBLE_EQ(cost->gpuSeconds, 240 * 0.3 * 3);
    EXPECT_FALSE(cost->usd.has_value());
    EXPECT_EQ(cost->checkpointRuns, 3);
    const auto text = describeCost(*cost);
    EXPECT_EQ(text, "4.0 min of audio, set space4, about 216 GPU s (factor not measured), no price set, estimate");
    EXPECT_FALSE(text.contains("$"));
}

TEST(SeparationCost, PerGpuSecondPricesTheGpuTime)
{
    CostModel model;
    model.mode = CostModel::Mode::perGpuSecond;
    model.usdPerGpuSecond = 0.001;
    const auto cost = estimateServiceCost(240, space4(), unmeasuredHint, model);
    ASSERT_TRUE(cost.has_value());
    ASSERT_TRUE(cost->usd.has_value());
    EXPECT_DOUBLE_EQ(*cost->usd, 216 * 0.001);
    EXPECT_EQ(describeCost(*cost), "4.0 min of audio, set space4, about 216 GPU s (factor not measured), about $0.22, estimate");
}

TEST(SeparationCost, AMeasuredFactorReplacesTheServersHint)
{
    CostModel model;
    model.measuredFactor = 0.1;
    const auto cost = estimateServiceCost(600, space4(), unmeasuredHint, model);
    ASSERT_TRUE(cost.has_value());
    EXPECT_DOUBLE_EQ(cost->factor, 0.1);
    EXPECT_TRUE(cost->factorMeasured);
    EXPECT_DOUBLE_EQ(cost->gpuSeconds, 600 * 0.1 * 3);
    EXPECT_EQ(describeCost(*cost), "10.0 min of audio, set space4, about 180 GPU s, no price set, estimate");
}

TEST(SeparationCost, AServerMeasuredHintCountsAsMeasured)
{
    const auto cost = estimateServiceCost(60, space4(), CostHint{0.2, true}, CostModel{});
    ASSERT_TRUE(cost.has_value());
    EXPECT_TRUE(cost->factorMeasured);
    EXPECT_FALSE(describeCost(*cost).contains("not measured"));
}

TEST(SeparationCost, ModalPresetIsTheDatedA10Rate)
{
    const auto modal = CostModel::modalA10();
    EXPECT_EQ(modal.mode, CostModel::Mode::perGpuSecond);
    EXPECT_DOUBLE_EQ(modal.usdPerGpuSecond, 0.000306);
    const auto cost = estimateServiceCost(240, space4(), unmeasuredHint, modal);
    ASSERT_TRUE(cost.has_value());
    EXPECT_NEAR(*cost->usd, 216 * 0.000306, 1e-12);
    EXPECT_TRUE(describeCost(*cost).endsWith("about $0.07, estimate"));
}

TEST(SeparationCost, NonsenseInputsGiveNoEstimate)
{
    auto noRuns = space4();
    noRuns.checkpointRuns = 0;
    EXPECT_FALSE(estimateServiceCost(60, noRuns, unmeasuredHint, CostModel{}).has_value());
    EXPECT_FALSE(estimateServiceCost(-1, space4(), unmeasuredHint, CostModel{}).has_value());
    EXPECT_FALSE(estimateServiceCost(60, space4(), CostHint{-0.3, false}, CostModel{}).has_value());
}

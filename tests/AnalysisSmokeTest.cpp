// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
// Proves that a3-analysis configures, compiles and links into the program; real use comes later.
#include "Sections.h"

#include <gtest/gtest.h>

TEST(AnalysisSmoke, FeatureBuilderLinks)
{
    sections::FeatureBuilder builder(44100.0, 0.0, 0.5);
    EXPECT_TRUE(builder.finish().frames.empty());
}

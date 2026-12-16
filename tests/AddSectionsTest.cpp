// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "AddSections.h"
#include "ui/TinyA3mkv.h"

#include <a3t/Attachments.h>
#include <a3t/Writer.h>

#include <gtest/gtest.h>

#include <sstream>

namespace
{
struct AddSectionsFixture : ::testing::Test
{
    tiny::TempDir temp;

    juce::File track(const juce::String& name, bool grid = true, double seconds = 24.0)
    {
        tiny::Spec spec;
        spec.seconds = seconds;
        spec.stems = 4;
        spec.grid = grid;
        spec.waveform = false;
        return tiny::write(temp.dir, name, spec);
    }
    static bool never() { return false; }
};
} // namespace

using AddSections = AddSectionsFixture;

TEST_F(AddSections, AFileWithAGridGetsItsSectionFeaturesStored)
{
    const auto file = track("a");
    ASSERT_FALSE(a3t::readSectionFeatures(file).has_value());
    const auto result = addSectionsToFile(file, false, never);
    ASSERT_EQ(result.outcome, SectionsOutcome::added) << result.detail;
    const auto stored = a3t::readSectionFeatures(file);
    ASSERT_TRUE(stored.has_value());
    EXPECT_GT(stored->frames(), 0);
    EXPECT_TRUE(a3t::verifyTrack(file).ok);
}

TEST_F(AddSections, ASecondRunLeavesTheFileAlone)
{
    const auto file = track("a");
    ASSERT_EQ(addSectionsToFile(file, false, never).outcome, SectionsOutcome::added);
    juce::MemoryBlock before, after;
    file.loadFileAsData(before);
    EXPECT_EQ(addSectionsToFile(file, false, never).outcome, SectionsOutcome::skipped);
    file.loadFileAsData(after);
    EXPECT_EQ(before, after);
}

TEST_F(AddSections, ADryRunWritesNothing)
{
    const auto file = track("a");
    juce::MemoryBlock before, after;
    file.loadFileAsData(before);
    EXPECT_EQ(addSectionsToFile(file, true, never).outcome, SectionsOutcome::wouldAdd);
    file.loadFileAsData(after);
    EXPECT_EQ(before, after);
}

TEST_F(AddSections, WithoutAStoredGridNothingIsGuessed)
{
    const auto file = track("a", false);
    const auto result = addSectionsToFile(file, false, never);
    EXPECT_EQ(result.outcome, SectionsOutcome::refused) << result.detail;
    EXPECT_FALSE(a3t::readSectionFeatures(file).has_value());
}

TEST_F(AddSections, TheCommandCountsAndExitsCleanOnAFolder)
{
    track("a");
    track("b");
    std::ostringstream out, err;
    AddSectionsOptions options;
    options.target = temp.dir;
    EXPECT_EQ(addSections(options, never, out, err), 0) << err.str() << out.str();
    EXPECT_NE(out.str().find("2 added"), std::string::npos) << out.str();
}

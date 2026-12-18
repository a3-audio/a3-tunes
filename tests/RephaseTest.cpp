// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "Rephase.h"
#include "ui/TinyA3mkv.h"

#include <a3t/Reader.h>

#include <gtest/gtest.h>

#include <sstream>

namespace
{
// At 120 BPM a bar is 2 s: a stored first beat of 1.994 s is a downbeat 6 ms before the start.
constexpr double barSeconds = 2.0;
constexpr double lateOne = 1.994;

struct RephaseFixture : ::testing::Test
{
    tiny::TempDir temp;

    juce::File track(const juce::String& name, double firstBeat, bool corrected = false)
    {
        tiny::Spec spec;
        spec.firstBeat = firstBeat;
        spec.gridCorrected = corrected;
        return tiny::write(temp.dir, name, spec);
    }

    static double storedFirstBeat(const juce::File& file)
    {
        return a3t::openTrack(file).data.analysis.grid->firstBeat;
    }

    static bool never() { return false; }
};
} // namespace

using Rephase = RephaseFixture;

TEST_F(Rephase, ADryRunSaysWhatItWouldMoveAndWritesNothing)
{
    const auto file = track("late", lateOne);
    const auto result = rephaseFile(file, false);
    EXPECT_EQ(result.outcome, RephaseOutcome::wouldMove) << result.detail;
    EXPECT_NEAR(result.firstBeat, lateOne - barSeconds, 1e-9);
    EXPECT_NEAR(storedFirstBeat(file), lateOne, 1e-9);
}

TEST_F(Rephase, WritingMovesOnlyTheFirstBeatABarEarlier)
{
    const auto file = track("late", lateOne);
    const auto before = a3t::openTrack(file).data;

    const auto result = rephaseFile(file, true);
    ASSERT_EQ(result.outcome, RephaseOutcome::moved) << result.detail;

    const auto after = a3t::openTrack(file).data;
    ASSERT_TRUE(after.analysis.grid.has_value());
    EXPECT_NEAR(after.analysis.grid->firstBeat, lateOne - barSeconds, 1e-6);
    EXPECT_DOUBLE_EQ(after.analysis.grid->bpm, before.analysis.grid->bpm);
    EXPECT_FALSE(after.analysis.grid->corrected) << "a repair of the analysis, not a hand correction";
    EXPECT_EQ(after.revision, before.revision + 1);
    EXPECT_EQ(after.uuid, before.uuid);
}

TEST_F(Rephase, AGridWhoseFirstBarIsRightIsLeftAlone)
{
    const auto file = track("fine", 0.5);
    EXPECT_EQ(rephaseFile(file, true).outcome, RephaseOutcome::unchanged);
    EXPECT_NEAR(storedFirstBeat(file), 0.5, 1e-9);
}

TEST_F(Rephase, AGridCorrectedByHandIsTheDjsAndNeverTouched)
{
    const auto file = track("hand", lateOne, true);
    EXPECT_EQ(rephaseFile(file, true).outcome, RephaseOutcome::skipped);
    EXPECT_NEAR(storedFirstBeat(file), lateOne, 1e-9);
}

TEST_F(Rephase, AFolderIsADryRunUnlessToldToWrite)
{
    const auto late = track("late", lateOne);
    track("fine", 0.5);

    std::ostringstream out, err;
    RephaseOptions options;
    options.target = temp.dir;
    EXPECT_EQ(rephase(options, never, out, err), 0) << err.str();
    EXPECT_NEAR(storedFirstBeat(late), lateOne, 1e-9);
    EXPECT_NE(out.str().find("1 would move"), std::string::npos) << out.str();

    options.write = true;
    std::ostringstream out2;
    EXPECT_EQ(rephase(options, never, out2, err), 0) << err.str();
    EXPECT_NEAR(storedFirstBeat(late), lateOne - barSeconds, 1e-6);
    EXPECT_NE(out2.str().find("1 moved"), std::string::npos) << out2.str();
}

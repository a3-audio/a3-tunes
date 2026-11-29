// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "AddWaveform.h"
#include "Options.h"
#include "ToolRunner.h"
#include "WaveformPeaks.h"
#include "ui/TinyA3mkv.h"

#include <a3t/Writer.h>

#include <gtest/gtest.h>

#include <sstream>

namespace
{
struct AddWaveformFixture : ::testing::Test
{
    tiny::TempDir temp;
    juce::File dir() const { return temp.dir; }

    juce::File plain(const juce::String& name, double seconds = 2.0, int stems = 4)
    {
        tiny::Spec spec;
        spec.waveform = false;
        spec.seconds = seconds;
        spec.stems = stems;
        return tiny::write(dir(), name, spec);
    }

    static juce::MemoryBlock bytesOf(const juce::File& file)
    {
        juce::MemoryBlock block;
        file.loadFileAsData(block);
        return block;
    }

    static bool never() { return false; }
};
} // namespace

using AddWaveform = AddWaveformFixture;

TEST_F(AddWaveform, AFileWithoutAWaveformGetsOneThatFitsItsTracksAndLength)
{
    const auto file = plain("a");
    ASSERT_FALSE(a3t::readWaveform(file).has_value());

    const auto result = addWaveformToFile(file, 150, false, never);
    ASSERT_EQ(result.outcome, WaveformOutcome::added) << result.detail;

    const auto waveform = a3t::readWaveform(file);
    ASSERT_TRUE(waveform.has_value());
    EXPECT_EQ(waveform->tracks, 5);
    EXPECT_EQ(waveform->columnsPerSecond, 150);
    EXPECT_EQ(waveform->columns(), 300); // 2 s x 150
}

TEST_F(AddWaveform, ThePeaksAreTheSineAmplitudesOfEachTrack)
{
    const auto file = plain("a");
    ASSERT_EQ(addWaveformToFile(file, 150, false, never).outcome, WaveformOutcome::added);
    const auto waveform = *a3t::readWaveform(file);

    // tiny::sample: amplitude 0.25 on every track, a different pitch per track; 0.25 x 127 = 31.75
    for (int t = 0; t < 5; ++t)
        for (int c = 10; c < 290; ++c) // away from the edges, where a column may start mid-cycle
        {
            const auto at = (size_t)((t * 300 + c) * 2);
            EXPECT_NEAR(waveform.peaks[at], -32, 1) << "track " << t << " column " << c;
            EXPECT_NEAR(waveform.peaks[at + 1], 32, 1) << "track " << t << " column " << c;
        }
}

TEST_F(AddWaveform, TheResultPassesTheLibrariesVerify)
{
    const auto file = plain("a");
    ASSERT_EQ(addWaveformToFile(file, 150, false, never).outcome, WaveformOutcome::added);
    const auto verified = a3t::verifyTrack(file);
    EXPECT_TRUE(verified.ok) << verified.error;
}

TEST_F(AddWaveform, AnotherColumnRateIsHonoured)
{
    const auto file = plain("a");
    ASSERT_EQ(addWaveformToFile(file, 50, false, never).outcome, WaveformOutcome::added);
    const auto waveform = *a3t::readWaveform(file);
    EXPECT_EQ(waveform.columnsPerSecond, 50);
    EXPECT_EQ(waveform.columns(), 100);
}

TEST_F(AddWaveform, ATrackWithoutStemsGetsOneTrackOfPeaks)
{
    const auto file = plain("a", 1.0, 0);
    ASSERT_EQ(addWaveformToFile(file, 150, false, never).outcome, WaveformOutcome::added);
    EXPECT_EQ(a3t::readWaveform(file)->tracks, 1);
}

TEST_F(AddWaveform, AFileThatHasAWaveformIsSkippedAndLeftByteIdentical)
{
    tiny::Spec spec; // the fixture writes a waveform by default
    const auto file = tiny::write(dir(), "has", spec);
    const auto before = bytesOf(file);

    const auto result = addWaveformToFile(file, 150, false, never);
    EXPECT_EQ(result.outcome, WaveformOutcome::skipped);
    EXPECT_TRUE(result.detail.contains("already")) << result.detail;
    EXPECT_EQ(bytesOf(file), before);
}

TEST_F(AddWaveform, DryRunComputesAndChecksButWritesNothing)
{
    const auto file = plain("a");
    const auto before = bytesOf(file);

    const auto result = addWaveformToFile(file, 150, true, never);
    EXPECT_EQ(result.outcome, WaveformOutcome::wouldAdd) << result.detail;
    EXPECT_EQ(bytesOf(file), before);
    EXPECT_FALSE(a3t::readWaveform(file).has_value());
}

TEST_F(AddWaveform, AFileThatIsNotAnA3mkvIsRefusedByName)
{
    const auto junk = dir().getChildFile("junk.a3mkv");
    ASSERT_TRUE(junk.replaceWithText("this is not matroska"));
    const auto result = addWaveformToFile(junk, 150, false, never);
    EXPECT_EQ(result.outcome, WaveformOutcome::refused);
    EXPECT_EQ(junk.loadFileAsString(), "this is not matroska");
}

TEST_F(AddWaveform, AMissingFileIsRefused)
{
    EXPECT_EQ(addWaveformToFile(dir().getChildFile("nope.a3mkv"), 150, false, never).outcome, WaveformOutcome::refused);
}

TEST_F(AddWaveform, AFileWithDamagedMetadataIsRefusedAndKept)
{
    const auto file = plain("a");
    // a3t.json gone: audio only, as a plain Matroska
    const auto bare = dir().getChildFile("bare.mkv");
    ASSERT_TRUE(testaudio::runTool({"ffmpeg", "-v", "error", "-y", "-i", file.getFullPathName(), "-map", "0:a:0", "-c", "copy",
                                    bare.getFullPathName()}))
        << "ffmpeg needed";
    const auto before = bytesOf(bare);
    const auto result = addWaveformToFile(bare, 150, false, never);
    EXPECT_EQ(result.outcome, WaveformOutcome::refused) << result.detail;
    EXPECT_EQ(bytesOf(bare), before);
}

TEST_F(AddWaveform, ACancelledRunWritesNothing)
{
    const auto file = plain("a");
    const auto before = bytesOf(file);
    const auto result = addWaveformToFile(file, 150, false, [] { return true; });
    EXPECT_EQ(result.outcome, WaveformOutcome::interrupted);
    EXPECT_EQ(bytesOf(file), before);
}

// ---- the directory run ---------------------------------------------------------------------

TEST_F(AddWaveform, ADirectoryIsScannedRecursivelyForA3mkvFilesOnly)
{
    plain("top");
    const auto nested = dir().getChildFile("a/b");
    ASSERT_TRUE(nested.createDirectory().wasOk());
    tiny::Spec spec;
    spec.waveform = false;
    const auto deep = tiny::write(nested, "deep", spec);
    dir().getChildFile("notes.txt").replaceWithText("x");

    const auto found = findA3mkvFiles(dir());
    ASSERT_EQ(found.size(), 2);
    EXPECT_TRUE(found.contains(dir().getChildFile("top.a3mkv")));
    EXPECT_TRUE(found.contains(deep));
}

TEST_F(AddWaveform, ASymlinkedFileOrFolderIsNotFollowed)
{
    const auto outside = juce::File::getSpecialLocation(juce::File::tempDirectory).getChildFile("a3tunes-out-" + juce::Uuid().toString());
    ASSERT_TRUE(outside.createDirectory().wasOk());
    tiny::Spec spec;
    spec.waveform = false;
    const auto real = tiny::write(outside, "real", spec);
    const auto scanned = dir().getChildFile("scan");
    ASSERT_TRUE(scanned.createDirectory().wasOk());
    ASSERT_TRUE(real.createSymbolicLink(scanned.getChildFile("link.a3mkv"), true));
    ASSERT_TRUE(outside.createSymbolicLink(scanned.getChildFile("dirlink"), true));

    EXPECT_EQ(findA3mkvFiles(scanned).size(), 0);
    outside.deleteRecursively();
}

TEST_F(AddWaveform, ARunReportsEachFileAndCountsThem)
{
    plain("one");
    plain("two");
    tiny::Spec spec;
    tiny::write(dir(), "three", spec); // has one already
    dir().getChildFile("junk.a3mkv").replaceWithText("nope");

    AddWaveformOptions options;
    options.target = dir();
    std::ostringstream out, err;
    EXPECT_EQ(addWaveform(options, never, out, err), 2); // the junk file is refused
    const auto text = juce::String(out.str());
    EXPECT_TRUE(text.contains("one.a3mkv")) << text;
    EXPECT_TRUE(text.contains("skipped")) << text;
    EXPECT_TRUE(text.contains("refused")) << text;
    EXPECT_TRUE(text.contains("2 added, 1 skipped, 1 refused, 0 failed")) << text;
    EXPECT_TRUE(a3t::readWaveform(dir().getChildFile("one.a3mkv")).has_value());
    EXPECT_TRUE(a3t::readWaveform(dir().getChildFile("two.a3mkv")).has_value());
}

TEST_F(AddWaveform, ACleanRunExitsZero)
{
    plain("one");
    AddWaveformOptions options;
    options.target = dir();
    std::ostringstream out, err;
    EXPECT_EQ(addWaveform(options, never, out, err), 0) << out.str() << err.str();
}

TEST_F(AddWaveform, ACancelStopsBetweenFilesAndExitsTwo)
{
    plain("one");
    plain("two");
    int polls = 0;
    AddWaveformOptions options;
    options.target = dir();
    std::ostringstream out, err;
    // not cancelled for the first file's start, cancelled afterwards
    const auto code = addWaveform(options, [&] { return ++polls > 1; }, out, err);
    EXPECT_EQ(code, 2);
    EXPECT_TRUE(juce::String(out.str()).contains("interrupted")) << out.str();
}

TEST_F(AddWaveform, ATargetThatDoesNotExistIsAnError)
{
    AddWaveformOptions options;
    options.target = dir().getChildFile("missing");
    std::ostringstream out, err;
    EXPECT_EQ(addWaveform(options, never, out, err), 2);
    EXPECT_TRUE(juce::String(err.str()).contains("missing")) << err.str();
}

// ---- arguments -------------------------------------------------------------------------------

TEST(AddWaveformOptions, ParsesTargetDryRunAndColumns)
{
    juce::String error;
    const auto options = parseAddWaveform({"/x/lib", "--dry-run", "--columns-per-second", "75"}, error);
    ASSERT_TRUE(options.has_value()) << error;
    EXPECT_EQ(options->target, juce::File("/x/lib"));
    EXPECT_TRUE(options->dryRun);
    EXPECT_EQ(options->columnsPerSecond, 75);
}

TEST(AddWaveformOptions, DefaultsToTheFormatsSuggestion)
{
    juce::String error;
    const auto options = parseAddWaveform({"/x/lib"}, error);
    ASSERT_TRUE(options.has_value()) << error;
    EXPECT_FALSE(options->dryRun);
    EXPECT_EQ(options->columnsPerSecond, defaultColumnsPerSecond);
}

TEST(AddWaveformOptions, RefusesBadArguments)
{
    juce::String error;
    EXPECT_FALSE(parseAddWaveform({}, error).has_value());
    EXPECT_TRUE(error.contains("missing"));
    EXPECT_FALSE(parseAddWaveform({"a", "b"}, error).has_value());
    EXPECT_FALSE(parseAddWaveform({"a", "--bogus"}, error).has_value());
    EXPECT_FALSE(parseAddWaveform({"a", "--columns-per-second"}, error).has_value());
    EXPECT_FALSE(parseAddWaveform({"a", "--columns-per-second", "0"}, error).has_value());
    EXPECT_FALSE(parseAddWaveform({"a", "--columns-per-second", "1001"}, error).has_value());
    EXPECT_FALSE(parseAddWaveform({"a", "--columns-per-second", "fast"}, error).has_value());
}

// ---- the program -----------------------------------------------------------------------------

TEST_F(AddWaveform, TheProgramAddsTheWaveformAndHonoursDryRun)
{
    const auto file = plain("cli");
    const auto before = bytesOf(file);
    ProcessToolRunner process;

    auto dry = process.run(juce::File(A3TUNES_PATH), {"add-waveform", file.getFullPathName(), "--dry-run"}, {}, 60000);
    EXPECT_EQ(dry.exitCode, 0) << dry.err;
    EXPECT_TRUE(dry.out.contains("would add")) << dry.out;
    EXPECT_EQ(bytesOf(file), before);

    auto real = process.run(juce::File(A3TUNES_PATH), {"add-waveform", file.getFullPathName()}, {}, 60000);
    EXPECT_EQ(real.exitCode, 0) << real.err;
    EXPECT_TRUE(a3t::readWaveform(file).has_value());
    EXPECT_TRUE(a3t::verifyTrack(file).ok);
}

TEST_F(AddWaveform, TheProgramExitsTwoOnAUsageError)
{
    ProcessToolRunner process;
    auto result = process.run(juce::File(A3TUNES_PATH), {"add-waveform"}, {}, 30000);
    EXPECT_EQ(result.exitCode, 2);
    EXPECT_TRUE(result.err.contains("add-waveform")) << result.err;
}

// ---- the shared column arithmetic -----------------------------------------------------------

TEST(ColumnPeaksAccumulator, GivesTheSameColumnsHoweverTheFramesAreCut)
{
    constexpr int rate = 44100, perSecond = 150, columns = 150;
    std::vector<float> samples(rate);
    for (int i = 0; i < rate; ++i)
        samples[(size_t)i] = 0.5f * (float)std::sin(0.05 * i) * (float)(i % 7) / 7.0f;

    auto run = [&](int piece) {
        std::vector<std::int8_t> peaks;
        ColumnPeaks accumulator(rate, perSecond, columns, peaks);
        for (int at = 0; at < rate; at += piece)
        {
            const float* channel = samples.data() + at;
            accumulator.add(&channel, 1, std::min(piece, rate - at));
        }
        accumulator.finish();
        return peaks;
    };
    const auto whole = run(rate);
    EXPECT_EQ(whole.size(), (size_t)(columns * 2));
    EXPECT_EQ(run(1), whole);
    EXPECT_EQ(run(293), whole);
    EXPECT_EQ(run(65536), whole);
}

TEST(ColumnPeaksAccumulator, PadsTheColumnsPastTheEndWithZeroAndIgnoresFramesPastTheLast)
{
    std::vector<std::int8_t> peaks;
    ColumnPeaks accumulator(1000, 10, 4, peaks); // 100 frames a column
    std::vector<float> samples(150, 1.0f);
    const float* channel = samples.data();
    accumulator.add(&channel, 1, 150);
    accumulator.finish();
    ASSERT_EQ(peaks.size(), 8u);
    EXPECT_EQ(peaks[1], 127);
    EXPECT_EQ(peaks[3], 127); // half a column
    EXPECT_EQ(peaks[5], 0);
    EXPECT_EQ(peaks[7], 0);

    std::vector<std::int8_t> shortRun;
    ColumnPeaks trimmed(1000, 10, 1, shortRun);
    trimmed.add(&channel, 1, 150); // longer than its one column
    trimmed.finish();
    ASSERT_EQ(shortRun.size(), 2u);
}

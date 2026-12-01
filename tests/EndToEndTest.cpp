// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
// prepare end to end with the real analysis and the real event rules (in-process), only the
// separator (Modal) faked, and with no Python or ffmpeg on PATH. Skipped unless A3TUNES_E2E=1; run it with
//   A3TUNES_E2E=1 ./build/a3tunes-tests --gtest_filter='EndToEnd*'
#include "A3mkvInfo.h"
#include "A3mkvStemReader.h"
#include "Prepare.h"
#include "PathGuard.h"
#include "TestAudio.h"
#include "a3t/Reader.h"
#include "a3t/Writer.h"

#include <gtest/gtest.h>

#include <cmath>
#include <cstdlib>
#include <regex>
#include <sstream>

namespace
{
constexpr double clipSeconds = 10.0;

bool e2eEnabled()
{
    const char* flag = std::getenv("A3TUNES_E2E");
    return flag != nullptr && juce::String(flag) == "1";
}

// A bin dir holding only what the fake separator's shell script calls: no python, no ffmpeg.
bool makeSeparatorOnlyBin(const juce::File& bin)
{
    if (!bin.createDirectory().wasOk())
        return false;
    for (const char* name : {"basename", "dirname", "mkdir", "cp"})
    {
        auto found = findTool(name, {});
        if (!found || !found->createSymbolicLink(bin.getChildFile(name), true))
            return false;
    }
    return true;
}

struct EndToEnd : ::testing::Test
{
    juce::TemporaryFile temp;
    juce::File root;

    void SetUp() override
    {
        if (!e2eEnabled())
            GTEST_SKIP() << "A3TUNES_E2E is not 1: the end-to-end test was not run";
        root = temp.getFile();
        ASSERT_TRUE(root.createDirectory().wasOk());
    }

    void TearDown() override { root.deleteRecursively(); }
};
} // namespace

TEST_F(EndToEnd, PreparedTrackVerifiesAndStemDecksReaderAcceptsIt)
{
    // The input is a 44.1 kHz stereo mix; the fake separator hands back the same groove mix as
    // each of the four stems (same length, so the writer accepts them).
    auto music = root.getChildFile("music");
    ASSERT_TRUE(music.createDirectory().wasOk());
    const auto input = music.getChildFile("E2E Track.wav");
    const auto stem = root.getChildFile("stem.flac");
    const auto untagged = root.getChildFile("untagged.wav");
    ASSERT_TRUE(testaudio::writeGrooveMix(untagged, clipSeconds, {44100.0, 2, 24, false}));
    // The test writes the input's tags with ffmpeg; prepare itself runs without it.
    if (!testaudio::tagWithFfmpeg(untagged, input, {{"artist", "E2E Artist"}, {"album", "E2E Album"}}))
        GTEST_SKIP() << "ffmpeg not available: the test cannot write the input's tags";
    ASSERT_TRUE(testaudio::writeGrooveMix(stem, clipSeconds, {44100.0, 2, 24, true}));

    // A tools dir with the fake separator only.
    const auto tools = root.getChildFile("tools");
    ASSERT_TRUE(tools.createDirectory().wasOk());
    const auto fakeSeparator = juce::File(A3T_FAKE_TOOLS_DIR).getChildFile("fake-stemseparator.sh");
    ASSERT_TRUE(fakeSeparator.createSymbolicLink(tools.getChildFile("stemseparator"), true));
    const auto bin = root.getChildFile("bin");
    ASSERT_TRUE(makeSeparatorOnlyBin(bin));

    PrepareEnvironment environment;
    environment.home = root.getChildFile("home");
    environment.variables.set("MODAL_TOKEN_ID", "ak-e2e-not-a-token");
    environment.variables.set("MODAL_TOKEN_SECRET", "as-e2e-not-a-token");
    environment.tempRoot = root.getChildFile("tmp");
    ASSERT_TRUE(environment.tempRoot.createDirectory().wasOk());

    PrepareOptions options;
    options.input = input;
    options.out = root.getChildFile("out");
    options.toolsDir = tools;

    setenv("A3T_FAKE_STEM", stem.getFullPathName().toRawUTF8(), 1);
    ProcessToolRunner runner;
    std::ostringstream progress, errors;
    int exitCode = -1;
    {
        PathGuard path(bin.getFullPathName());
        exitCode = prepare(options, environment, runner, progress, errors);
    }
    unsetenv("A3T_FAKE_STEM");
    ASSERT_EQ(exitCode, 0) << progress.str() << errors.str();

    const auto output = options.out.getChildFile("E2E Track.a3mkv");
    EXPECT_TRUE(a3t::verifyTrack(output).ok) << a3t::verifyTrack(output).error;

    // StemDeck's own listing and stem reader (a3-analysis, the code StemDeck links).
    const auto info = readA3mkvInfo(output);
    EXPECT_EQ(info.status, a3t::Status::ok);
    EXPECT_TRUE(info.fiveTrack);
    EXPECT_EQ(info.title, "E2E Track");
    EXPECT_NEAR(info.lengthSeconds, clipSeconds, 0.01);
    for (int slot = 0; slot < 4; ++slot)
    {
        auto reader = A3mkvStemReader::open(output, slot);
        ASSERT_NE(reader, nullptr) << "stem " << slot;
        EXPECT_EQ(reader->lengthInSamples, (juce::int64)std::llround(clipSeconds * 44100.0));
    }

    // What StemDeck needs so that no first-load analysis runs.
    auto opened = a3t::openTrack(output);
    ASSERT_EQ(opened.status, a3t::Status::ok) << opened.error;
    EXPECT_EQ(opened.data.track.artist, "E2E Artist");
    EXPECT_EQ(opened.data.track.album, "E2E Album");
    bool artistTag = false;
    for (const auto& tag : opened.data.track.tags)
        artistTag = artistTag || (tag.name.equalsIgnoreCase("artist") && tag.value == "E2E Artist");
    EXPECT_TRUE(artistTag) << "the input's tags are kept in track.tags";
    EXPECT_EQ(opened.layout.audioTracks, 5);
    ASSERT_TRUE(opened.data.stemSource.has_value());
    EXPECT_EQ(opened.data.stemSource->method, "a3-stem-separator");
    ASSERT_TRUE(opened.data.analysis.grid.has_value());
    EXPECT_NEAR(opened.data.analysis.grid->bpm, 120.0, 0.5);
    ASSERT_TRUE(opened.data.stemSource->createdAt.has_value());
    EXPECT_TRUE(std::regex_match(opened.data.stemSource->createdAt->toStdString(),
                                 std::regex(R"(\d{4}-\d\d-\d\dT\d\d:\d\d:\d\dZ)")));
    EXPECT_FALSE(opened.data.events.empty()) << "the event rules produced no events";
    EXPECT_TRUE(a3t::readWaveform(output).has_value());
    EXPECT_TRUE(a3t::readSectionFeatures(output).has_value());
}

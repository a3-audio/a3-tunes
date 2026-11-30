// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "FakeToolRunner.h"
#include "ModalToken.h"
#include "Separator.h"
#include "ToolRunner.h"

#include <juce_audio_formats/juce_audio_formats.h>

#include <gtest/gtest.h>

#include <regex>
#include <stdlib.h>

namespace
{
juce::File fakeTool(const juce::String& name)
{
    return juce::File(A3T_FAKE_TOOLS_DIR).getChildFile(name);
}

const ModalToken token{"ak-IdShouldNeverAppear17", "as-SecretShouldNeverAppear42"};

bool mentionsToken(const juce::String& text)
{
    return text.contains(token.id) || text.contains(token.secret);
}

// A silent stereo FLAC of `seconds` at 44.1 kHz, 24-bit.
void writeSilentFlac(const juce::File& file, double seconds)
{
    file.deleteFile();
    juce::FlacAudioFormat flac;
    std::unique_ptr<juce::OutputStream> stream(file.createOutputStream().release());
    ASSERT_NE(stream, nullptr);
    auto options = juce::AudioFormatWriterOptions{}
                       .withSampleRate(44100.0)
                       .withNumChannels(2)
                       .withBitsPerSample(24);
    auto writer = flac.createWriterFor(stream, options);
    ASSERT_NE(writer, nullptr);
    const auto total = (int)(seconds * 44100.0);
    juce::AudioBuffer<float> block(2, 4096);
    block.clear();
    for (int done = 0; done < total; done += block.getNumSamples())
        writer->writeFromAudioSampleBuffer(block, 0, std::min(block.getNumSamples(), total - done));
}

double lengthInSeconds(const juce::File& file)
{
    juce::AudioFormatManager formats;
    formats.registerBasicFormats();
    std::unique_ptr<juce::AudioFormatReader> reader(formats.createReaderFor(file));
    return reader == nullptr ? -1.0 : (double)reader->lengthInSamples / reader->sampleRate;
}

juce::Array<juce::File> filesBelow(const juce::File& dir)
{
    return dir.findChildFiles(juce::File::findFiles, true, "*", juce::File::FollowSymlinks::no);
}

struct EnvGuard
{
    juce::String name;
    EnvGuard(const juce::String& n, const juce::String& value) : name(n)
    {
        setenv(name.toRawUTF8(), value.toRawUTF8(), 1);
    }
    ~EnvGuard() { unsetenv(name.toRawUTF8()); }
};

// A temporary tree: the input track in a folder of its own, the one-second stem the fake writes,
// and an empty work dir.
struct SeparationFixture : ::testing::Test
{
    juce::TemporaryFile rootTemp;
    juce::File root, input, workDir, stem;

    void SetUp() override
    {
        root = rootTemp.getFile();
        ASSERT_TRUE(root.getChildFile("music").createDirectory().wasOk());
        input = root.getChildFile("music/a098 Track.flac");
        writeSilentFlac(input, 2.0);
        stem = root.getChildFile("stem.flac");
        writeSilentFlac(stem, 1.0);
        workDir = root.getChildFile("work");
        ASSERT_TRUE(workDir.createDirectory().wasOk());
    }

    void TearDown() override { root.deleteRecursively(); }

    SeparationJob job(const juce::String& models = "space4") const
    {
        SeparationJob j;
        j.input = input;
        j.workDir = workDir;
        j.models = models;
        j.separator = fakeTool("fake-stemseparator.sh");
        return j;
    }
};

} // namespace

TEST(Separator, CheckpointRunsPerModelSet)
{
    EXPECT_EQ(checkpointRunsFor("space4"), 3);
    EXPECT_EQ(checkpointRunsFor("space4sw"), 3);
    EXPECT_EQ(checkpointRunsFor("space4polar"), 3);
    EXPECT_EQ(checkpointRunsFor("space4deux"), 3);
    EXPECT_EQ(checkpointRunsFor("specialist"), 2);
    EXPECT_EQ(checkpointRunsFor("ensemble4"), 2);
    EXPECT_EQ(checkpointRunsFor("sw4"), 1);
    EXPECT_EQ(checkpointRunsFor("htdemucs_ft"), 4);
    EXPECT_FALSE(checkpointRunsFor("space5").has_value());
}

TEST(Separator, ModelSetsAreTheOnesItKnows)
{
    const auto sets = modelSetNames();
    EXPECT_EQ(sets.size(), 8);
    EXPECT_EQ(sets[0], "space4") << "the default comes first";
    for (const auto& set : sets)
        EXPECT_TRUE(checkpointRunsFor(set).has_value()) << set;
}

TEST(Separator, CostPerMinuteOfAModelSet)
{
    const auto cost = costFor(60.0, "space4");
    ASSERT_TRUE(cost.has_value());
    EXPECT_NEAR(cost->gpuSeconds, 54.0, 1e-9); // 60 s x 0.3 x 3
    EXPECT_NEAR(cost->usd, 54.0 * 0.000306, 1e-12);
    EXPECT_FALSE(costFor(60.0, "space5").has_value());
    EXPECT_EQ(describeCostPerMinute(*costFor(60.0, "sw4")),
              "sw4: about 18 GPU s and $0.006 per minute of audio, estimate");
}

TEST_F(SeparationFixture, EstimateCostForAFourMinuteTrack)
{
    auto track = root.getChildFile("four-minutes.flac");
    writeSilentFlac(track, 240.0);

    juce::String problem;
    auto cost = estimateCost(track, "space4", problem);
    ASSERT_TRUE(cost.has_value()) << problem;
    EXPECT_NEAR(cost->audioSeconds, 240.0, 0.01);
    EXPECT_EQ(cost->modelSet, "space4");
    EXPECT_NEAR(cost->gpuSeconds, 216.0, 0.01); // 240 s x 0.3 x 3 checkpoint runs
    EXPECT_NEAR(cost->usd, 216.0 * 0.000306, 1e-9);
    EXPECT_EQ(describeCost(*cost), "4.0 min of audio, set space4, about 216 GPU s, about $0.07, estimate");
}

TEST_F(SeparationFixture, EstimateCostRefusesAnUnknownSetByName)
{
    juce::String problem;
    EXPECT_FALSE(estimateCost(input, "space5", problem).has_value());
    EXPECT_TRUE(problem.contains("space5"));
}

TEST_F(SeparationFixture, EstimateCostNamesAFileItCannotRead)
{
    auto bogus = root.getChildFile("not-audio.flac");
    ASSERT_TRUE(bogus.replaceWithText("hello"));
    juce::String problem;
    EXPECT_FALSE(estimateCost(bogus, "space4", problem).has_value());
    EXPECT_TRUE(problem.contains("not-audio.flac"));
}

TEST_F(SeparationFixture, EstimateCostRefusesAFileWithoutAudio)
{
    auto empty = root.getChildFile("empty.flac");
    writeSilentFlac(empty, 0.0);
    juce::String problem;
    EXPECT_FALSE(estimateCost(empty, "space4", problem).has_value());
    EXPECT_TRUE(problem.contains("empty.flac")) << problem;
}

TEST(Separator, UtcTimestampHasTheFormThatVerifyAccepts)
{
    juce::Time t(2026, 10, 28, 9, 5, 7, 0, false); // months count from 0: November
    EXPECT_EQ(utcTimestamp(t), "2026-11-28T09:05:07Z");
}

TEST_F(SeparationFixture, SeparateLeavesTheFourStemsInTheWorkDir)
{
    EnvGuard stemSource("A3T_FAKE_STEM", stem.getFullPathName());
    ProcessToolRunner runner;
    auto result = separate(job(), token, runner);
    ASSERT_TRUE(result.ok) << result.error;

    for (const auto& file : result.stems)
    {
        EXPECT_EQ(file.getParentDirectory(), workDir);
        EXPECT_NEAR(lengthInSeconds(file), 1.0, 0.001);
    }
    EXPECT_TRUE(result.stems[0].getFileName().contains("1"));
    EXPECT_TRUE(result.stems[3].getFileName().contains("4"));
    EXPECT_EQ(filesBelow(workDir).size(), 4) << "the separator's staging must be gone";

    EXPECT_EQ(result.source.method, "a3-stem-separator");
    EXPECT_EQ(result.source.modelSet, "space4");
    EXPECT_EQ(result.source.separatorVersion, ""); // no checkout given
    EXPECT_TRUE(std::regex_match(result.source.createdAt.toStdString(),
                                 std::regex(R"(\d{4}-\d\d-\d\dT\d\d:\d\d:\d\dZ)")))
        << result.source.createdAt;
}

TEST_F(SeparationFixture, TheSeparatorsOriginalsFolderIsNotSearched)
{
    // The separator keeps a copy of its input in originals/; named like a stem, it must not count.
    auto stemLike = root.getChildFile("music/track - 1 - low.flac");
    ASSERT_TRUE(input.moveFileTo(stemLike));
    auto j = job();
    j.input = stemLike;
    EnvGuard stemSource("A3T_FAKE_STEM", stem.getFullPathName());
    ProcessToolRunner runner;
    auto result = separate(j, token, runner);
    ASSERT_TRUE(result.ok) << result.error;
    EXPECT_NEAR(lengthInSeconds(result.stems[0]), 1.0, 0.001);
}

TEST_F(SeparationFixture, AFailingSeparatorLeavesNoFilesAndNoToken)
{
    EnvGuard stemSource("A3T_FAKE_STEM", stem.getFullPathName());
    EnvGuard mode("A3T_FAKE_SEPARATOR_MODE", "fail");
    ProcessToolRunner runner;
    auto result = separate(job(), token, runner);
    EXPECT_FALSE(result.ok);
    EXPECT_TRUE(result.error.contains("exit code 1")) << result.error;
    EXPECT_FALSE(mentionsToken(result.error));
    EXPECT_EQ(filesBelow(workDir).size(), 0);
}

TEST_F(SeparationFixture, AMissingStemFailsByNumberAndLeavesNoFiles)
{
    EnvGuard stemSource("A3T_FAKE_STEM", stem.getFullPathName());
    EnvGuard mode("A3T_FAKE_SEPARATOR_MODE", "missing");
    ProcessToolRunner runner;
    auto result = separate(job(), token, runner);
    EXPECT_FALSE(result.ok);
    EXPECT_TRUE(result.error.contains("stem 4")) << result.error;
    EXPECT_EQ(filesBelow(workDir).size(), 0);
}

TEST_F(SeparationFixture, TheTokenReachesOnlyTheChildsEnvironment)
{
    FakeToolRunner fake; // answers exit 0 without writing anything
    fake.scripted.push_back(ToolResult{0, {}, {}, false});
    separate(job("specialist"), token, fake);

    ASSERT_EQ(fake.calls.size(), 1u);
    const auto& call = fake.calls[0];
    EXPECT_EQ(call.exe, fakeTool("fake-stemseparator.sh"));
    EXPECT_FALSE(mentionsToken(call.args.joinIntoString(" ")));
    EXPECT_EQ(call.environment, environmentFor(token));
    EXPECT_EQ(call.args[0], input.getFullPathName());
    auto valueAfter = [&](const char* flag) { return call.args[call.args.indexOf(flag) + 1]; };
    EXPECT_EQ(valueAfter("--models"), "specialist");
    EXPECT_EQ(valueAfter("--format"), "flac");
    EXPECT_TRUE(juce::File(valueAfter("--library")).isAChildOf(workDir));
    EXPECT_TRUE(call.args.contains("--title"));
}

TEST_F(SeparationFixture, AnUnknownSetOrAMissingSeparatorStartsNothing)
{
    FakeToolRunner fake;
    auto unknown = separate(job("space5"), token, fake);
    EXPECT_FALSE(unknown.ok);
    EXPECT_TRUE(unknown.error.contains("space5"));

    auto noTool = job();
    noTool.separator = root.getChildFile("venv/bin/stemseparator");
    auto missing = separate(noTool, token, fake);
    EXPECT_FALSE(missing.ok);
    EXPECT_TRUE(missing.error.contains("a3tunes setup")) << missing.error;

    EXPECT_TRUE(fake.calls.empty());
}

// ---- setup -------------------------------------------------------------------------------

namespace
{
struct SetupFixture : ::testing::Test
{
    juce::TemporaryFile rootTemp;
    juce::File root;
    SetupJob setup;

    void SetUp() override
    {
        root = rootTemp.getFile();
        auto checkout = root.getChildFile("a3-stem-separator");
        ASSERT_TRUE(checkout.createDirectory().wasOk());
        ASSERT_TRUE(checkout.getChildFile("modal_app.py").replaceWithText("# app\n"));
        setup.checkout = checkout;
        setup.venv = root.getChildFile("venv");
        setup.script = fakeTool("echo-args.sh");
    }

    void TearDown() override { root.deleteRecursively(); }
};
} // namespace

TEST_F(SetupFixture, InstallsWithoutTheTokenThenDeploysWithItInTheEnvironmentOnly)
{
    FakeToolRunner fake;
    fake.scripted.push_back(ToolResult{0, {}, {}, false});
    juce::String problem;
    ASSERT_TRUE(setupSeparator(setup, token, fake, problem)) << problem;

    ASSERT_EQ(fake.calls.size(), 2u);
    EXPECT_EQ(fake.calls[0].exe, setup.script);
    EXPECT_EQ(fake.calls[0].args.joinIntoString("|"),
              setup.checkout.getFullPathName() + "|" + setup.venv.getFullPathName());
    EXPECT_EQ(fake.calls[0].environment.size(), 0);

    EXPECT_EQ(fake.calls[1].exe, setup.venv.getChildFile("bin/modal"));
    EXPECT_EQ(fake.calls[1].args.joinIntoString("|"),
              "deploy|" + setup.checkout.getChildFile("modal_app.py").getFullPathName());
    EXPECT_EQ(fake.calls[1].environment, environmentFor(token));
    for (const auto& call : fake.calls)
        EXPECT_FALSE(mentionsToken(call.args.joinIntoString(" ")));
}

TEST_F(SetupFixture, RecordsTheCheckoutsVersionBesideTheVenv)
{
    ASSERT_TRUE(setup.checkout.getChildFile(".git").createDirectory().wasOk());
    FakeToolRunner fake;
    fake.scripted.push_back(ToolResult{0, {}, {}, false});
    fake.scripted.push_back(ToolResult{0, {}, {}, false});
    fake.scripted.push_back(ToolResult{0, "v03.3-2-gabc1234-dirty\n", {}, false});
    juce::String problem;
    ASSERT_TRUE(setupSeparator(setup, token, fake, problem)) << problem;

    ASSERT_EQ(fake.calls.size(), 3u);
    EXPECT_EQ(fake.calls[2].exe.getFileName(), "git");
    EXPECT_EQ(fake.calls[2].args.joinIntoString("|"),
              "-C|" + setup.checkout.getFullPathName() + "|describe|--always|--dirty");
    EXPECT_EQ(fake.calls[2].environment.size(), 0);
    EXPECT_EQ(readSeparatorVersion(setup.venv), "v03.3-2-gabc1234-dirty");
}

TEST_F(SetupFixture, AnUndescribableCheckoutLeavesNoStaleVersion)
{
    ASSERT_TRUE(setup.venv.createDirectory().wasOk());
    ASSERT_TRUE(separatorVersionFile(setup.venv).replaceWithText("old\n"));
    FakeToolRunner fake;
    fake.scripted.push_back(ToolResult{0, {}, {}, false}); // no .git: git is not asked
    juce::String problem;
    ASSERT_TRUE(setupSeparator(setup, token, fake, problem)) << problem;
    EXPECT_EQ(fake.calls.size(), 2u);
    EXPECT_FALSE(separatorVersionFile(setup.venv).exists());
    EXPECT_EQ(readSeparatorVersion(setup.venv), "");
}

TEST_F(SetupFixture, AFailedDeployLeavesNoStaleVersion)
{
    ASSERT_TRUE(setup.venv.createDirectory().wasOk());
    ASSERT_TRUE(separatorVersionFile(setup.venv).replaceWithText("old\n"));
    FakeToolRunner fake;
    fake.scripted.push_back(ToolResult{0, {}, {}, false});
    fake.scripted.push_back(ToolResult{1, {}, "deploy refused", false});
    juce::String problem;
    EXPECT_FALSE(setupSeparator(setup, token, fake, problem));
    EXPECT_FALSE(separatorVersionFile(setup.venv).exists());
}

TEST_F(SetupFixture, AMalformedVersionIsNotRecorded)
{
    ASSERT_TRUE(setup.checkout.getChildFile(".git").createDirectory().wasOk());
    for (const auto& said : {juce::String("v1\ninjected: yes\n"), juce::String::repeatedString("a", 65)})
    {
        FakeToolRunner fake;
        fake.scripted.push_back(ToolResult{0, {}, {}, false});
        fake.scripted.push_back(ToolResult{0, {}, {}, false});
        fake.scripted.push_back(ToolResult{0, said, {}, false});
        juce::String problem;
        ASSERT_TRUE(setupSeparator(setup, token, fake, problem)) << problem;
        EXPECT_FALSE(separatorVersionFile(setup.venv).exists()) << said;
    }
}

TEST_F(SetupFixture, AMalformedVersionRecordReadsAsNone)
{
    ASSERT_TRUE(setup.venv.createDirectory().wasOk());
    auto record = separatorVersionFile(setup.venv);
    ASSERT_TRUE(record.replaceWithText("v1\ninjected"));
    EXPECT_EQ(readSeparatorVersion(setup.venv), "");
    ASSERT_TRUE(record.replaceWithText(juce::String::repeatedString("a", 65)));
    EXPECT_EQ(readSeparatorVersion(setup.venv), "");
    ASSERT_TRUE(record.replaceWithText("v1\tx"));
    EXPECT_EQ(readSeparatorVersion(setup.venv), "");
    ASSERT_TRUE(record.replaceWithText(juce::String::repeatedString("a", 64) + "\n"));
    EXPECT_EQ(readSeparatorVersion(setup.venv), juce::String::repeatedString("a", 64));
}

TEST_F(SetupFixture, AFailedInstallStopsBeforeTheDeploy)
{
    FakeToolRunner fake;
    fake.scripted.push_back(ToolResult{1, {}, "Python 3.12 or newer is missing", false});
    juce::String problem;
    EXPECT_FALSE(setupSeparator(setup, token, fake, problem));
    EXPECT_EQ(fake.calls.size(), 1u);
    EXPECT_TRUE(problem.contains("Python 3.12")) << problem;
}

TEST_F(SetupFixture, AFailedDeployNeverEchoesTheToken)
{
    FakeToolRunner fake; // a fake does not redact: the setup must do it itself
    fake.scripted.push_back(ToolResult{0, {}, {}, false});
    fake.scripted.push_back(ToolResult{1, {}, "invalid token " + token.id + ":" + token.secret, false});
    juce::String problem;
    EXPECT_FALSE(setupSeparator(setup, token, fake, problem));
    EXPECT_TRUE(problem.contains("modal deploy")) << problem;
    EXPECT_FALSE(mentionsToken(problem)) << problem;
}

TEST_F(SetupFixture, ACheckoutWithoutTheModalAppStartsNothing)
{
    setup.checkout = root;
    FakeToolRunner fake;
    juce::String problem;
    EXPECT_FALSE(setupSeparator(setup, token, fake, problem));
    EXPECT_TRUE(problem.contains("modal_app.py"));
    EXPECT_TRUE(fake.calls.empty());
}

TEST(Separator, TheSetupScriptNeverTouchesATokenAndChecksPython)
{
    auto script = juce::File(A3T_FAKE_TOOLS_DIR).getParentDirectory().getParentDirectory()
                      .getChildFile("tools/setup-separator-venv.sh");
    ASSERT_TRUE(script.existsAsFile());
    auto text = script.loadFileAsString();
    EXPECT_FALSE(text.containsIgnoreCase("token"));
    EXPECT_FALSE(text.contains("modal.toml"));
    EXPECT_TRUE(text.contains("3, 12"));
}

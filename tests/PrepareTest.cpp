// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "FakeToolRunner.h"
#include "InputTags.h"
#include "PathGuard.h"
#include "Prepare.h"
#include "PreparedEvents.h"
#include "TestAudio.h"
#include "a3t/Audio.h"
#include "a3t/Reader.h"
#include "a3t/Writer.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <cstdlib>
#include <regex>
#include <stdexcept>
#include <sys/stat.h>
#include <sstream>
#include <unistd.h>

namespace
{
const juce::String tokenId = "ak-IdShouldNeverAppear17";
const juce::String tokenSecret = "as-SecretShouldNeverAppear42";
constexpr double trackSeconds = 20.0;

bool makeExecutable(const juce::File& file)
{
    return file.getParentDirectory().createDirectory().wasOk() && file.replaceWithText("#!/bin/sh\nexit 0\n")
        && file.setExecutePermission(true);
}

juce::String argAfter(const juce::StringArray& args, const juce::String& option)
{
    return args[args.indexOf(option) + 1];
}

// What the fake separator writes per stem: the groove, silence, or a groove of the wrong length.
enum class StemKind { groove, silence, tooShort };

struct PrepareFixture : ::testing::Test
{
    juce::TemporaryFile temp;
    juce::File root, input, out, toolsDir;
    PrepareOptions options;
    PrepareEnvironment environment;
    FakeToolRunner runner;
    std::ostringstream progress, errors;

    StemKind stemKind = StemKind::groove;
    bool separatorFails = false;
    bool interruptDuringSeparation = false;
    bool interruptAfterSeparation = false;
    juce::File stemLibrary; // where the separator was told to write the stems
    juce::StringPairArray separatorEnvironment;

    void SetUp() override
    {
        root = temp.getFile();
        ASSERT_TRUE(root.getChildFile("music").createDirectory().wasOk());
        input = root.getChildFile("music/My Track.wav");
        ASSERT_TRUE(testaudio::writeGrooveMix(input, trackSeconds, {44100.0, 2, 24, false}));
        out = root.getChildFile("out");
        toolsDir = root.getChildFile("tools");
        ASSERT_TRUE(toolsDir.createDirectory().wasOk());

        environment.home = root.getChildFile("home");
        ASSERT_TRUE(makeExecutable(environment.home.getChildFile(".local/share/a3-tunes/separator/bin/stemseparator")));
        environment.variables.set("MODAL_TOKEN_ID", tokenId);
        environment.variables.set("MODAL_TOKEN_SECRET", tokenSecret);
        environment.tempRoot = root.getChildFile("tmp");
        ASSERT_TRUE(environment.tempRoot.createDirectory().wasOk());
        clearInterrupt();

        options.input = input;
        options.out = out;
        options.toolsDir = toolsDir;

        runner.handler = [this](const FakeToolRunner::Call& call) { return fakeTool(call); };
    }

    void TearDown() override
    {
        clearInterrupt();
        root.deleteRecursively();
    }

    ToolResult fakeTool(const FakeToolRunner::Call& call)
    {
        const auto name = call.exe.getFileName();
        if (name == "stemseparator")
            return fakeSeparator(call);
        return {};
    }

    // Writes the set as the real separator does: <library>/<input's folder>/<title> - N - <name>.flac.
    ToolResult fakeSeparator(const FakeToolRunner::Call& call)
    {
        separatorEnvironment = call.environment;
        if (interruptDuringSeparation)
        {
            requestInterrupt(); // as SIGINT would, while the tool runs
            ToolResult r;
            r.interrupted = true;
            return r;
        }
        stemLibrary = juce::File(argAfter(call.args, "--library"));
        auto dir = stemLibrary.getChildFile("music");
        dir.createDirectory();
        const auto title = argAfter(call.args, "--title");
        const char* names[] = {"low", "tops", "music", "vocals"};
        const auto count = separatorFails ? 2 : 4;
        for (int s = 0; s < count; ++s)
        {
            auto file = dir.getChildFile(title + " - " + juce::String(s + 1) + " - " + names[s] + ".flac");
            if (stemKind == StemKind::silence)
                testaudio::write(file, trackSeconds, {}, [](int, juce::int64) { return 0.0f; });
            else
                testaudio::writeGrooveStem(file, s, stemKind == StemKind::tooShort ? trackSeconds - 1.0 : trackSeconds);
        }
        ToolResult r;
        r.exitCode = separatorFails ? 1 : 0;
        if (interruptAfterSeparation)
            requestInterrupt(); // Ctrl-C just after the stems came back
        if (separatorFails)
            r.err = "Modal rejected the token " + call.environment["MODAL_TOKEN_SECRET"];
        return r;
    }

    int run() { return prepare(options, environment, runner, progress, errors); }

    juce::File output() const { return out.getChildFile("My Track.a3mkv"); }

    // The events of the groove stems the fake separator writes, made from a copy of them.
    std::vector<a3t::Event> groovesEvents(const a3t::Grid& grid) const
    {
        const auto dir = root.getChildFile("groove-copy");
        dir.createDirectory();
        EventsJob job;
        job.labels = {"low", "tops", "music", "vocals"};
        for (int s = 0; s < 4; ++s)
        {
            job.stems[(size_t)s] = dir.getChildFile(juce::String(s + 1) + ".flac");
            testaudio::writeGrooveStem(job.stems[(size_t)s], s, trackSeconds);
        }
        job.grid.bpm = grid.bpm;
        job.grid.firstBeat = grid.firstBeat;
        auto result = prepareEvents(job);
        dir.deleteRecursively();
        return result.events;
    }

    juce::Array<juce::File> filesBelow(const juce::File& dir) const
    {
        return dir.findChildFiles(juce::File::findFiles | juce::File::findDirectories, true, "*",
                                  juce::File::FollowSymlinks::no);
    }

    juce::String listing(const juce::File& dir) const
    {
        juce::StringArray names;
        for (const auto& f : filesBelow(dir))
            names.add(f.getRelativePathFrom(dir));
        return names.joinIntoString(", ");
    }

    void expectNoToken() const
    {
        for (const auto& text : {progress.str(), errors.str()})
        {
            EXPECT_EQ(text.find(tokenId.toStdString()), std::string::npos) << text;
            EXPECT_EQ(text.find(tokenSecret.toStdString()), std::string::npos) << text;
        }
    }

    juce::File keptRoot() const { return environment.home.getChildFile(".local/share/a3-tunes/kept"); }

    juce::Array<juce::File> keptFolders() const
    {
        return keptRoot().findChildFiles(juce::File::findDirectories, false, "*", juce::File::FollowSymlinks::no);
    }

    // A failure after the paid separation: the stems survive in one kept folder, owner-only, with a
    // note naming the stage, and the error names the folder. Nothing else is left.
    void expectStemsKept(const juce::String& stage) const
    {
        EXPECT_TRUE(!out.exists() || filesBelow(out).isEmpty()) << listing(out);
        EXPECT_TRUE(filesBelow(environment.tempRoot).isEmpty()) << listing(environment.tempRoot);
        const auto kept = keptFolders();
        ASSERT_EQ(kept.size(), 1) << listing(keptRoot());
        const auto& folder = kept[0];
        EXPECT_TRUE(folder.getFileName().contains("My Track")) << folder.getFileName();
        struct stat info {};
        ASSERT_EQ(stat(folder.getFullPathName().toRawUTF8(), &info), 0);
        EXPECT_EQ(info.st_mode & 0777, 0700u);

        auto stems = folder.findChildFiles(juce::File::findFiles, false, "*.flac");
        stems.sort();
        ASSERT_EQ(stems.size(), 4) << listing(folder);
        EXPECT_EQ(stems[0].getFileName(), "My Track - 1 - low.flac");
        EXPECT_EQ(stems[3].getFileName(), "My Track - 4 - vocals.flac");
        const auto note = folder.getChildFile("kept.txt").loadFileAsString();
        EXPECT_TRUE(note.contains(input.getFullPathName())) << note;
        EXPECT_TRUE(note.contains("space4")) << note;
        EXPECT_TRUE(note.contains(stage)) << note;
        EXPECT_TRUE(errors.str().find(folder.getFullPathName().toStdString()) != std::string::npos) << errors.str();
        expectNoToken();
    }

    // A failed prepare leaves no file and no folder of its own in --out, and no work dir.
    void expectNothingLeft() const
    {
        EXPECT_TRUE(keptFolders().isEmpty()) << "nothing was paid for, nothing to keep: " << listing(keptRoot());
        EXPECT_TRUE(!out.exists() || filesBelow(out).isEmpty()) << listing(out);
        EXPECT_TRUE(filesBelow(environment.tempRoot).isEmpty()) << listing(environment.tempRoot);
    }
};
} // namespace

TEST_F(PrepareFixture, WritesAVerifiedTrackWithStemsGridWaveformSectionsAndEvents)
{
    ASSERT_TRUE(environment.home.getChildFile(".local/share/a3-tunes/separator/a3tunes-separator-version")
                    .replaceWithText("v03.3-2-gabc1234\n"));
    ASSERT_EQ(run(), 0) << errors.str();
    expectNoToken();

    EXPECT_TRUE(a3t::verifyTrack(output()).ok) << a3t::verifyTrack(output()).error;
    auto opened = a3t::openTrack(output());
    ASSERT_EQ(opened.status, a3t::Status::ok) << opened.error;
    EXPECT_EQ(opened.layout.audioTracks, 5);
    EXPECT_EQ(opened.layout.stemCount(), 4);

    const auto& data = opened.data;
    EXPECT_EQ(data.track.title, "My Track");
    auto track0 = a3t::probeAudio(output(), 0);
    ASSERT_TRUE(track0.has_value());
    EXPECT_EQ(track0->codecName, "flac");
    EXPECT_EQ(track0->sampleRate, 44100);
    EXPECT_EQ(track0->bitDepth, 24);
    EXPECT_EQ(data.stems[0].label, "low");
    EXPECT_EQ(data.stems[3].label, "vocals");

    ASSERT_TRUE(data.analysis.grid.has_value());
    EXPECT_NEAR(data.analysis.grid->bpm, 120.0, 0.5);
    EXPECT_EQ(data.analysis.grid->method, juce::String("unknown"));
    ASSERT_TRUE(data.analysis.bpm.has_value());
    EXPECT_NEAR(*data.analysis.bpm, 120.0, 0.5);

    ASSERT_TRUE(data.stemSource.has_value());
    EXPECT_EQ(data.stemSource->method, "a3-stem-separator");
    EXPECT_EQ(data.stemSource->modelSet, juce::String("space4"));
    EXPECT_EQ(data.stemSource->separatorVersion, juce::String("v03.3-2-gabc1234"));
    ASSERT_TRUE(data.stemSource->createdAt.has_value());
    EXPECT_TRUE(std::regex_match(data.stemSource->createdAt->toStdString(),
                                 std::regex(R"(\d{4}-\d\d-\d\dT\d\d:\d\d:\d\dZ)")));

    EXPECT_FALSE(data.events.empty());
    EXPECT_EQ(data.events, groovesEvents(*data.analysis.grid)) << "the events of the stems the separator gave";

    auto waveform = a3t::readWaveform(output());
    ASSERT_TRUE(waveform.has_value());
    EXPECT_EQ(waveform->tracks, 5);
    EXPECT_EQ(waveform->columnsPerSecond, 150);
    EXPECT_TRUE(a3t::readSectionFeatures(output()).has_value());

    EXPECT_EQ(filesBelow(out).size(), 1) << "only the track: " << listing(out);
    EXPECT_TRUE(stemLibrary.isAChildOf(environment.tempRoot)) << stemLibrary.getFullPathName();
    EXPECT_FALSE(stemLibrary.isAChildOf(out)) << "a library scan of --out would see the work dir";
    EXPECT_TRUE(filesBelow(environment.tempRoot).isEmpty()) << listing(environment.tempRoot);
    EXPECT_EQ(separatorEnvironment["MODAL_TOKEN_SECRET"], tokenSecret) << "the token reaches the separator by environment";
    EXPECT_TRUE(progress.str().find("min of audio") != std::string::npos) << progress.str();
}

TEST_F(PrepareFixture, TheInputsTagsReachTheTrackBlock)
{
    const auto tagged = root.getChildFile("music/Aera - Turn It Up.flac");
    if (!testaudio::tagWithFfmpeg(input, tagged,
                                  {{"title", "Turn It Up"}, {"artist", "Aera"}, {"album", "Turn It Up EP"},
                                   {"track", "1/3"}, {"disc", "1/1"}, {"date", "2025-06-06"},
                                   {"album_artist", "Aera"}, {"REPLAYGAIN_TRACK_GAIN", "-7.64"},
                                   {"copyright", "Exit Strategy"}}))
        GTEST_SKIP() << "ffmpeg not available: cannot write a tagged FLAC";
    options.input = tagged;
    ASSERT_EQ(run(), 0) << errors.str();

    auto opened = a3t::openTrack(out.getChildFile("Aera - Turn It Up.a3mkv"));
    ASSERT_EQ(opened.status, a3t::Status::ok) << opened.error;
    const auto& track = opened.data.track;
    EXPECT_EQ(track.title, "Turn It Up") << "the tag wins over the file name";
    EXPECT_EQ(track.artist, "Aera");
    EXPECT_EQ(track.album, "Turn It Up EP");
    EXPECT_EQ(track.albumArtist, "Aera");
    EXPECT_EQ(track.year, 2025);
    EXPECT_EQ(track.trackNo, 1);
    EXPECT_EQ(track.discNo, 1);
    EXPECT_EQ(track.gainDb, 0.0);
    EXPECT_TRUE(track.comment.isEmpty() && track.sourceId.isEmpty());

    // Everything the file carries stays verbatim in track.tags, in file order.
    const auto expected = sourceTagsOf(readInputTags(tagged)).tags;
    ASSERT_GE(expected.size(), 9u);
    ASSERT_EQ(track.tags.size(), expected.size());
    for (size_t i = 0; i < expected.size(); ++i)
    {
        EXPECT_EQ(track.tags[i].name, expected[i].name) << i;
        EXPECT_EQ(track.tags[i].value, expected[i].value) << i;
    }
    const auto valueOfTag = [&](const juce::String& name) {
        for (const auto& tag : track.tags)
            if (tag.name == name)
                return tag.value;
        return juce::String("<missing>");
    };
    EXPECT_EQ(valueOfTag("copyright"), "Exit Strategy");
    EXPECT_EQ(valueOfTag("REPLAYGAIN_TRACK_GAIN"), "-7.64");
    EXPECT_EQ(valueOfTag("album_artist"), "Aera");
    EXPECT_TRUE(errors.str().find("skipped") == std::string::npos) << errors.str();
}

TEST_F(PrepareFixture, ATagTheFormatWouldRefuseIsSkippedAndCounted)
{
    const auto tagged = root.getChildFile("music/Bad Tag.flac");
    if (!testaudio::tagWithFfmpeg(input, tagged, {}) || !testaudio::runTool({"metaflac", "--remove-all-tags", tagged.getFullPathName()})
        || !testaudio::runTool({"metaflac", "--set-tag=COMMENT=bad Z value", "--set-tag=ARTIST=Aera", tagged.getFullPathName()}))
        GTEST_SKIP() << "ffmpeg or metaflac not available: cannot write a tagged FLAC";
    // metaflac refuses invalid UTF-8, so the Z is made one in the file itself.
    juce::MemoryBlock bytes;
    ASSERT_TRUE(tagged.loadFileAsData(bytes));
    const juce::String needle("bad Z value");
    const auto* data = static_cast<const char*>(bytes.getData());
    const auto* at = std::search(data, data + bytes.getSize(), needle.toRawUTF8(), needle.toRawUTF8() + needle.length());
    ASSERT_NE(at, data + bytes.getSize());
    bytes[(size_t)(at - data) + 4] = (char)0xFF;
    ASSERT_TRUE(tagged.replaceWithData(bytes.getData(), bytes.getSize()));

    options.input = tagged;
    EXPECT_EQ(run(), 0) << errors.str();
    EXPECT_NE(errors.str().find("1 tags skipped"), std::string::npos) << errors.str();
    auto opened = a3t::openTrack(out.getChildFile("Bad Tag.a3mkv"));
    ASSERT_EQ(opened.status, a3t::Status::ok) << opened.error;
    ASSERT_EQ(opened.data.track.tags.size(), 1u);
    EXPECT_EQ(opened.data.track.tags[0].name, "ARTIST");
    EXPECT_EQ(opened.data.track.artist, "Aera");
    EXPECT_TRUE(opened.data.track.comment.isEmpty());
}

TEST_F(PrepareFixture, AnInputWithoutTagsKeepsTheFileNameAsTitle)
{
    ASSERT_EQ(run(), 0) << errors.str();
    auto opened = a3t::openTrack(output());
    ASSERT_EQ(opened.status, a3t::Status::ok) << opened.error;
    EXPECT_EQ(opened.data.track.title, "My Track");
    EXPECT_TRUE(opened.data.track.artist.isEmpty());
    EXPECT_TRUE(opened.data.track.tags.empty()) << "a file without tags gets no tags key";
}

TEST_F(PrepareFixture, WorkDirsAreUniqueAndOwnerOnly)
{
    auto a = makeWorkDir(environment.tempRoot);
    auto b = makeWorkDir(environment.tempRoot);
    ASSERT_TRUE(a.has_value());
    ASSERT_TRUE(b.has_value());
    EXPECT_NE(*a, *b);
    EXPECT_TRUE(a->isAChildOf(environment.tempRoot));
    struct stat info {};
    ASSERT_EQ(stat(a->getFullPathName().toRawUTF8(), &info), 0);
    EXPECT_EQ(info.st_mode & 0777, 0700u);
    EXPECT_FALSE(makeWorkDir(root.getChildFile("no-such-folder")).has_value());
}

TEST_F(PrepareFixture, APredictableWorkDirLyingAroundIsNeverUsed)
{
    auto planted = environment.tempRoot.getChildFile("a3tunes-work");
    ASSERT_TRUE(planted.createDirectory().wasOk());
    ASSERT_EQ(run(), 0) << errors.str();
    EXPECT_FALSE(stemLibrary.isAChildOf(planted)) << stemLibrary.getFullPathName();
    const auto workDirName = stemLibrary.getRelativePathFrom(environment.tempRoot).upToFirstOccurrenceOf("/", false, false);
    EXPECT_TRUE(std::regex_match(workDirName.toStdString(), std::regex("a3tunes-[A-Za-z0-9]{6}")))
        << stemLibrary.getFullPathName();
}

TEST_F(PrepareFixture, NoWorkDirStopsBeforeTheSeparator)
{
    environment.tempRoot = root.getChildFile("no-such-folder");
    EXPECT_EQ(run(), 2);
    EXPECT_TRUE(runner.calls.empty());
    EXPECT_TRUE(errors.str().find("work") != std::string::npos) << errors.str();
}

TEST_F(PrepareFixture, AnOutThatIsAFileIsRefusedBeforeTheCost)
{
    ASSERT_TRUE(out.replaceWithText("not a folder"));
    for (const bool dryRun : {true, false})
    {
        options.dryRun = dryRun;
        errors.str({});
        progress.str({});
        EXPECT_EQ(run(), 2);
        EXPECT_TRUE(runner.calls.empty());
        EXPECT_EQ(progress.str().find("min of audio"), std::string::npos) << progress.str();
        EXPECT_TRUE(errors.str().find("not a directory") != std::string::npos) << errors.str();
        EXPECT_EQ(out.loadFileAsString(), "not a folder");
    }
}

TEST_F(PrepareFixture, AnOutBelowAReadOnlyFolderIsRefusedBeforeTheCost)
{
    if (::geteuid() == 0)
        GTEST_SKIP() << "root writes anywhere";
    auto locked = root.getChildFile("locked");
    ASSERT_TRUE(locked.createDirectory().wasOk());
    ASSERT_EQ(::chmod(locked.getFullPathName().toRawUTF8(), 0555), 0);
    options.out = locked.getChildFile("new/out");
    for (const bool dryRun : {true, false})
    {
        options.dryRun = dryRun;
        errors.str({});
        progress.str({});
        EXPECT_EQ(run(), 2);
        EXPECT_TRUE(runner.calls.empty());
        EXPECT_EQ(progress.str().find("min of audio"), std::string::npos) << progress.str();
        EXPECT_TRUE(errors.str().find(locked.getFullPathName().toStdString()) != std::string::npos) << errors.str();
        EXPECT_TRUE(errors.str().find("not writable") != std::string::npos) << errors.str();
    }
    EXPECT_FALSE(locked.getChildFile("new").exists());
    ::chmod(locked.getFullPathName().toRawUTF8(), 0755);
}

TEST_F(PrepareFixture, ANewOutSeveralLevelsBelowAWritableFolderWorks)
{
    options.out = root.getChildFile("a/b/out");
    ASSERT_EQ(run(), 0) << errors.str();
    EXPECT_TRUE(options.out.getChildFile("My Track.a3mkv").existsAsFile());
}

TEST_F(PrepareFixture, AnExistingOutputIsKeptWithoutForce)
{
    ASSERT_TRUE(out.createDirectory().wasOk());
    ASSERT_TRUE(output().replaceWithText("the old track"));

    EXPECT_EQ(run(), 2);
    EXPECT_EQ(output().loadFileAsString(), "the old track");
    EXPECT_TRUE(runner.calls.empty());
    EXPECT_TRUE(errors.str().find("--force") != std::string::npos) << errors.str();
}

TEST_F(PrepareFixture, ForceReplacesAnExistingOutput)
{
    ASSERT_TRUE(out.createDirectory().wasOk());
    ASSERT_TRUE(output().replaceWithText("the old track"));
    options.force = true;

    ASSERT_EQ(run(), 0) << errors.str();
    EXPECT_TRUE(a3t::verifyTrack(output()).ok);
}

TEST_F(PrepareFixture, AFailingSeparatorLeavesNothingAndNoToken)
{
    separatorFails = true;
    EXPECT_EQ(run(), 2);
    expectNothingLeft();
    expectNoToken();
    EXPECT_TRUE(errors.str().find("separator") != std::string::npos) << errors.str();
}

TEST_F(PrepareFixture, AFailingAnalysisKeepsThePaidStems)
{
    stemKind = StemKind::silence;
    EXPECT_EQ(run(), 2);
    expectStemsKept("analysis");
    EXPECT_TRUE(errors.str().find("no beat grid") != std::string::npos) << errors.str();
}

TEST_F(PrepareFixture, AFailingWriterKeepsThePaidStems)
{
    stemKind = StemKind::tooShort; // the writer refuses stems shorter than the original
    EXPECT_EQ(run(), 2);
    expectStemsKept("write");
    EXPECT_TRUE(errors.str().find("length") != std::string::npos) << errors.str();
}

TEST_F(PrepareFixture, AnInterruptWhileTheEventsArePreparedKeepsThePaidStems)
{
    environment.seams.onStage = [](const juce::String& stage) {
        if (stage == "events")
            requestInterrupt(); // as SIGINT would, while the rules measure the stems
    };
    EXPECT_EQ(run(), 2);
    expectStemsKept("events");
    EXPECT_TRUE(errors.str().find("interrupted") != std::string::npos) << errors.str();
}

TEST_F(PrepareFixture, TheEventsStepNeedsNoPythonAndNoFfmpeg)
{
    // Nothing on PATH and an empty --tools-dir: the events are made in-process or not at all.
    const auto emptyBin = root.getChildFile("empty-bin");
    ASSERT_TRUE(emptyBin.createDirectory().wasOk());
    PathGuard path(emptyBin.getFullPathName());
    juce::StringArray stagesSeen;
    environment.seams.onStage = [&stagesSeen](const juce::String& stage) { stagesSeen.add(stage); };

    ASSERT_EQ(run(), 0) << errors.str();
    EXPECT_TRUE(stagesSeen.contains("events") && stagesSeen.contains("write")) << stagesSeen.joinIntoString(",");
    ASSERT_EQ(runner.calls.size(), 1u) << "only the separator runs as a program";
    EXPECT_EQ(runner.calls[0].exe.getFileName(), "stemseparator");
    auto opened = a3t::openTrack(output());
    ASSERT_EQ(opened.status, a3t::Status::ok) << opened.error;
    EXPECT_FALSE(opened.data.events.empty());
    EXPECT_TRUE(progress.str().find("  rules") != std::string::npos) << progress.str();
}

TEST_F(PrepareFixture, ASeparatorFromToolsDirHasNoRecordedVersion)
{
    ASSERT_TRUE(environment.home.getChildFile(".local").deleteRecursively());
    ASSERT_TRUE(makeExecutable(toolsDir.getChildFile("stemseparator")));
    ASSERT_EQ(run(), 0) << errors.str();
    auto opened = a3t::openTrack(output());
    ASSERT_TRUE(opened.data.stemSource.has_value());
    EXPECT_FALSE(opened.data.stemSource->separatorVersion.has_value());
}

TEST_F(PrepareFixture, AMissingSeparatorStopsBeforeAnything)
{
    ASSERT_TRUE(environment.home.getChildFile(".local").deleteRecursively());
    EXPECT_EQ(run(), 2);
    EXPECT_TRUE(runner.calls.empty());
    EXPECT_TRUE(errors.str().find("stemseparator") != std::string::npos) << errors.str();
    EXPECT_TRUE(errors.str().find("a3tunes setup") != std::string::npos) << errors.str();
    EXPECT_TRUE(errors.str().find("--tools-dir") != std::string::npos) << errors.str();
    EXPECT_TRUE(errors.str().find("PATH") != std::string::npos) << errors.str();
}

TEST_F(PrepareFixture, NoTokenStopsBeforeAnything)
{
    environment.variables.clear();
    EXPECT_EQ(run(), 2);
    EXPECT_TRUE(runner.calls.empty());
    EXPECT_TRUE(errors.str().find("token") != std::string::npos) << errors.str();
    expectNothingLeft();
}

TEST_F(PrepareFixture, ADryRunPrintsTheCostAndTouchesNothing)
{
    options.dryRun = true;
    environment.variables.clear();
    ASSERT_TRUE(toolsDir.deleteRecursively());

    EXPECT_EQ(run(), 0) << errors.str();
    EXPECT_TRUE(runner.calls.empty());
    EXPECT_FALSE(out.exists());
    EXPECT_TRUE(progress.str().find("0.3 min of audio, set space4") != std::string::npos) << progress.str();
}

TEST_F(PrepareFixture, ATrackOverTwentyMinutesIsRefusedBeforeAnyUpload)
{
    // Mono 16 bit keeps the file small; the length is what counts.
    ASSERT_TRUE(testaudio::write(input, longestTrackSeconds + 1.0, {44100.0, 1, 16, false},
                                 [](int, juce::int64) { return 0.0f; }));
    EXPECT_EQ(run(), 2);
    EXPECT_TRUE(runner.calls.empty());
    EXPECT_TRUE(errors.str().find("20 min") != std::string::npos) << errors.str();
}

TEST_F(PrepareFixture, AnUnsupportedFormatIsRefusedByName)
{
    options.input = root.getChildFile("music/My Track.mp3");
    ASSERT_TRUE(options.input.replaceWithText("ID3"));
    EXPECT_EQ(run(), 2);
    EXPECT_TRUE(runner.calls.empty());
    EXPECT_TRUE(errors.str().find(".mp3") != std::string::npos) << errors.str();
}

TEST_F(PrepareFixture, A48kHzInputIsRefusedBeforeAnyUpload)
{
    // The separator resamples to 44.1 kHz with its own rounding of the length, which the writer's
    // exact length check would refuse after the paid separation for about half of all tracks.
    ASSERT_TRUE(testaudio::writeGrooveMix(input, trackSeconds, {48000.0, 2, 24, false}));
    EXPECT_EQ(run(), 2);
    EXPECT_TRUE(runner.calls.empty());
    EXPECT_FALSE(out.exists());
    EXPECT_TRUE(errors.str().find("48000 Hz") != std::string::npos) << errors.str();
    EXPECT_TRUE(errors.str().find("44.1 kHz") != std::string::npos) << errors.str();
    EXPECT_EQ(progress.str().find("min of audio"), std::string::npos) << "refused before the cost line";
}

TEST_F(PrepareFixture, MoreThanTwoChannelsAreRefusedBeforeAnyUpload)
{
    ASSERT_TRUE(testaudio::writeGrooveMix(input, trackSeconds, {44100.0, 3, 24, false}));
    EXPECT_EQ(run(), 2);
    EXPECT_TRUE(runner.calls.empty());
    EXPECT_FALSE(out.exists());
    EXPECT_TRUE(errors.str().find("3 channels") != std::string::npos) << errors.str();
}

TEST_F(PrepareFixture, AMono16BitInputAt44kHzBecomesA24BitTrack)
{
    ASSERT_TRUE(testaudio::writeGrooveMix(input, trackSeconds, {44100.0, 1, 16, false}));
    ASSERT_EQ(run(), 0) << errors.str();
    auto track0 = a3t::probeAudio(output(), 0);
    ASSERT_TRUE(track0.has_value());
    EXPECT_EQ(track0->codecName, "flac");
    EXPECT_EQ(track0->sampleRate, 44100);
    EXPECT_EQ(track0->bitDepth, 24);
    EXPECT_EQ(track0->channels, 1);
}

TEST_F(PrepareFixture, AnOutputThatAppearsDuringTheRunIsKeptWithoutForce)
{
    environment.seams.onStage = [this](const juce::String& stage) {
        if (stage == "events")
        {
            out.createDirectory();
            output().replaceWithText("someone else's track");
        }
    };
    EXPECT_EQ(run(), 2);
    EXPECT_EQ(output().loadFileAsString(), "someone else's track");
    EXPECT_TRUE(errors.str().find("--force") != std::string::npos) << errors.str();
    EXPECT_TRUE(filesBelow(environment.tempRoot).isEmpty()) << listing(environment.tempRoot);
    EXPECT_EQ(keptFolders().size(), 1) << "the stems were paid for";
}

TEST_F(PrepareFixture, AnInterruptAfterTheSeparationKeepsThePaidStems)
{
    interruptAfterSeparation = true;
    EXPECT_EQ(run(), 2);
    expectStemsKept("analysis");
    EXPECT_TRUE(errors.str().find("interrupted") != std::string::npos) << errors.str();
}

TEST_F(PrepareFixture, ASuccessKeepsNothingExtra)
{
    ASSERT_EQ(run(), 0) << errors.str();
    EXPECT_TRUE(keptFolders().isEmpty()) << listing(keptRoot());
}

TEST_F(PrepareFixture, ADryRunWithAnExistingOutputStillPrintsTheCost)
{
    ASSERT_TRUE(out.createDirectory().wasOk());
    ASSERT_TRUE(output().replaceWithText("the old track"));
    options.dryRun = true;

    EXPECT_EQ(run(), 0) << errors.str();
    EXPECT_TRUE(progress.str().find("min of audio") != std::string::npos) << progress.str();
    EXPECT_TRUE(errors.str().find("exists") != std::string::npos) << errors.str();
    EXPECT_EQ(output().loadFileAsString(), "the old track");
}

TEST_F(PrepareFixture, AnInterruptStopsTheRunAndLeavesNothing)
{
    interruptDuringSeparation = true;
    EXPECT_EQ(run(), 2);
    expectNothingLeft();
    EXPECT_TRUE(errors.str().find("interrupted") != std::string::npos) << errors.str();
    ASSERT_EQ(runner.calls.size(), 1u) << "nothing runs after the interrupt";
}

// The program itself, as a user would run it: no token anywhere, no tool on PATH.
TEST_F(PrepareFixture, DryRunContractOfTheProgram)
{
    auto emptyHome = root.getChildFile("empty-home");
    ASSERT_TRUE(emptyHome.createDirectory().wasOk());
    ProcessToolRunner process;
    auto result = process.run(juce::File("/usr/bin/env"),
                              {"-i", "HOME=" + emptyHome.getFullPathName(), "PATH=/nonexistent", A3TUNES_PATH,
                               "prepare", input.getFullPathName(), "--out", out.getFullPathName(), "--dry-run"},
                              {}, 30000);
    EXPECT_EQ(result.exitCode, 0) << result.err;
    EXPECT_TRUE(result.out.contains("0.3 min of audio, set space4")) << result.out;
    EXPECT_FALSE(out.exists());
}

// ---- keeping the paid stems: the hard cases ------------------------------------------------

namespace
{
juce::Array<juce::File> workDirsIn(const juce::File& tempRoot)
{
    return tempRoot.findChildFiles(juce::File::findDirectories, false, "a3tunes-*", juce::File::FollowSymlinks::no);
}
} // namespace

TEST_F(PrepareFixture, AStemThatCannotBeMovedStaysInTheWorkDirAndIsNamed)
{
    stemKind = StemKind::silence; // the analysis fails after the separation
    environment.seams.moveFile = [](const juce::File& from, const juce::File& to) {
        return to.getFileName().contains(" - 3 - ") ? false : moveStem(from, to);
    };
    EXPECT_EQ(run(), 2);

    const auto kept = keptFolders();
    ASSERT_EQ(kept.size(), 1) << listing(keptRoot());
    EXPECT_EQ(kept[0].findChildFiles(juce::File::findFiles, false, "*.flac").size(), 3) << listing(kept[0]);

    const auto work = workDirsIn(environment.tempRoot);
    ASSERT_EQ(work.size(), 1) << "the work dir must stay: " << listing(environment.tempRoot);
    EXPECT_EQ(work[0].findChildFiles(juce::File::findFiles, true, "3 - music.flac").size(), 1) << listing(work[0]);

    const auto incomplete = "INCOMPLETE: stems 3 were not moved, still in " + work[0].getFullPathName();
    EXPECT_TRUE(errors.str().find(incomplete.toStdString()) != std::string::npos) << errors.str();
    EXPECT_TRUE(kept[0].getChildFile("kept.txt").loadFileAsString().contains(incomplete));
}

TEST_F(PrepareFixture, NoKeptFolderLeavesTheWorkDirAndSaysWhere)
{
    stemKind = StemKind::silence;
    ASSERT_TRUE(keptRoot().getParentDirectory().createDirectory().wasOk());
    ASSERT_TRUE(keptRoot().replaceWithText("a file where the kept folder should be"));
    EXPECT_EQ(run(), 2);

    const auto work = workDirsIn(environment.tempRoot);
    ASSERT_EQ(work.size(), 1) << listing(environment.tempRoot);
    EXPECT_EQ(work[0].findChildFiles(juce::File::findFiles, true, "? - *.flac").size(), 4) << listing(work[0]);
    EXPECT_TRUE(errors.str().find("INCOMPLETE") != std::string::npos) << errors.str();
    EXPECT_TRUE(errors.str().find(work[0].getFullPathName().toStdString()) != std::string::npos) << errors.str();
}

TEST_F(PrepareFixture, AMoveThatThrowsLeavesTheUnmovedStemsInTheWorkDir)
{
    stemKind = StemKind::silence;
    environment.seams.moveFile = [](const juce::File& from, const juce::File& to) -> bool {
        if (to.getFileName().contains(" - 2 - "))
            throw std::runtime_error("disk gone");
        return moveStem(from, to);
    };
    EXPECT_EQ(run(), 2);

    const auto work = workDirsIn(environment.tempRoot);
    ASSERT_EQ(work.size(), 1) << "unmoved paid stems were deleted: " << listing(environment.tempRoot);
    for (const auto* name : {"2 - tops.flac", "3 - music.flac", "4 - vocals.flac"})
        EXPECT_EQ(work[0].findChildFiles(juce::File::findFiles, true, name).size(), 1) << name << ": " << listing(work[0]);
    EXPECT_TRUE(errors.str().find("INCOMPLETE") != std::string::npos) << errors.str();
    EXPECT_TRUE(errors.str().find(work[0].getFullPathName().toStdString()) != std::string::npos) << errors.str();
}

TEST_F(PrepareFixture, AThrowWhileMakingTheKeptFolderLeavesTheWorkDir)
{
    stemKind = StemKind::silence;
    environment.seams.onStage = [](const juce::String& stage) {
        if (stage == "keep")
            throw std::bad_alloc();
    };
    EXPECT_EQ(run(), 2);

    const auto work = workDirsIn(environment.tempRoot);
    ASSERT_EQ(work.size(), 1) << listing(environment.tempRoot);
    EXPECT_EQ(work[0].findChildFiles(juce::File::findFiles, true, "? - *.flac").size(), 4) << listing(work[0]);
    EXPECT_TRUE(errors.str().find("INCOMPLETE") != std::string::npos) << errors.str();
    EXPECT_TRUE(errors.str().find(work[0].getFullPathName().toStdString()) != std::string::npos) << errors.str();
}

TEST_F(PrepareFixture, AnExceptionInAStageKeepsTheStems)
{
    environment.seams.onStage = [](const juce::String& stage) {
        if (stage == "events")
            throw std::runtime_error("boom in the events stage");
    };
    EXPECT_EQ(run(), 2);
    expectStemsKept("events");
    EXPECT_TRUE(errors.str().find("boom in the events stage") != std::string::npos) << errors.str();
}

TEST_F(PrepareFixture, AnUnknownExceptionInAStageKeepsTheStems)
{
    environment.seams.onStage = [](const juce::String& stage) {
        if (stage == "waveform")
            throw 42;
    };
    EXPECT_EQ(run(), 2);
    expectStemsKept("waveform");
    EXPECT_TRUE(errors.str().find("unexpected error") != std::string::npos) << errors.str();
}

TEST_F(PrepareFixture, WithoutAUsableHomeTheStemsAreKeptInTheTempDir)
{
    stemKind = StemKind::silence;
    ASSERT_TRUE(makeExecutable(toolsDir.getChildFile("stemseparator")));
    environment.home = juce::File();
    EXPECT_EQ(run(), 2);

    const auto kept = environment.tempRoot.findChildFiles(juce::File::findDirectories, false, "a3tunes-kept-*");
    ASSERT_EQ(kept.size(), 1) << listing(environment.tempRoot);
    EXPECT_EQ(kept[0].findChildFiles(juce::File::findFiles, false, "*.flac").size(), 4) << listing(kept[0]);
    struct stat info {};
    ASSERT_EQ(stat(kept[0].getFullPathName().toRawUTF8(), &info), 0);
    EXPECT_EQ(info.st_mode & 0777, 0700u);
    EXPECT_EQ(workDirsIn(environment.tempRoot).size(), 1) << "only the kept folder: " << listing(environment.tempRoot);
    EXPECT_TRUE(errors.str().find(kept[0].getFullPathName().toStdString()) != std::string::npos) << errors.str();
}

TEST_F(PrepareFixture, ALongTitleIsCutToEightyBytesInTheKeptFolderName)
{
    stemKind = StemKind::silence;
    juce::String title;
    for (int i = 0; i < 80; ++i)
        title += juce::String::charToString((juce::juce_wchar)0x97f3); // 3 bytes each
    options.input = root.getChildFile("music/" + title + ".wav");
    ASSERT_TRUE(input.copyFileTo(options.input));
    EXPECT_EQ(run(), 2);

    const auto kept = keptFolders();
    ASSERT_EQ(kept.size(), 1) << listing(keptRoot());
    const auto name = kept[0].getFileName();
    const auto titlePart = name.fromFirstOccurrenceOf("-", false, false).fromFirstOccurrenceOf("-", false, false)
                               .upToLastOccurrenceOf("-", false, false);
    EXPECT_LE((int)titlePart.getNumBytesAsUTF8(), 80) << name;
    EXPECT_EQ(titlePart, title.substring(0, 26)) << name; // 26 x 3 = 78 bytes, cut on a character
    EXPECT_EQ(kept[0].findChildFiles(juce::File::findFiles, false, "*.flac").size(), 4) << listing(kept[0]);
}

TEST_F(PrepareFixture, TwoFailedRunsOfOneTrackKeepTwoFolders)
{
    stemKind = StemKind::silence;
    EXPECT_EQ(run(), 2);
    EXPECT_EQ(run(), 2);
    EXPECT_EQ(keptFolders().size(), 2) << listing(keptRoot());
}

TEST(TruncateUtf8, CutsOnACharacterBoundary)
{
    const auto text = juce::String::fromUTF8("ab\xc3\xa9\xe9\x9f\xb3"); // a b é 音: 1+1+2+3 bytes
    EXPECT_EQ(truncateUtf8(text, 7), text);
    EXPECT_EQ(truncateUtf8(text, 6), juce::String::fromUTF8("ab\xc3\xa9"));
    EXPECT_EQ(truncateUtf8(text, 3), "ab");
    EXPECT_EQ(truncateUtf8(text, 0), "");
}

namespace
{
struct MoveStemFixture : ::testing::Test
{
    juce::TemporaryFile temp;
    juce::File root, source;
    void SetUp() override
    {
        root = temp.getFile();
        ASSERT_TRUE(root.createDirectory().wasOk());
        source = root.getChildFile("1 - low.flac");
        ASSERT_TRUE(source.replaceWithText(juce::String::repeatedString("stem data ", 100000)));
    }
    void TearDown() override { root.deleteRecursively(); }
};

dev_t deviceOf(const juce::File& f)
{
    struct stat info {};
    return stat(f.getFullPathName().toRawUTF8(), &info) == 0 ? info.st_dev : 0;
}
} // namespace

TEST_F(MoveStemFixture, MovesWithinOneFileSystem)
{
    const auto before = source.loadFileAsString();
    auto target = root.getChildFile("kept/1 - low.flac");
    ASSERT_TRUE(target.getParentDirectory().createDirectory().wasOk());
    ASSERT_TRUE(moveStem(source, target));
    EXPECT_FALSE(source.exists());
    EXPECT_EQ(target.loadFileAsString(), before);
}

TEST_F(MoveStemFixture, MovesAcrossFileSystems)
{
    auto diskDir = juce::File(A3TUNES_TEST_DISK_DIR).getNonexistentChildFile("move-stem-test", "");
    ASSERT_TRUE(diskDir.createDirectory().wasOk());
    if (deviceOf(diskDir) == deviceOf(root))
    {
        diskDir.deleteRecursively();
        GTEST_SKIP() << "the build dir and the temp dir share a file system here";
    }
    const auto before = source.loadFileAsString();
    auto target = diskDir.getChildFile("1 - low.flac");
    const auto moved = moveStem(source, target);
    const auto after = target.loadFileAsString();
    diskDir.deleteRecursively();
    ASSERT_TRUE(moved);
    EXPECT_FALSE(source.exists());
    EXPECT_EQ(after, before);
}

TEST_F(MoveStemFixture, AFailedMoveLeavesTheSource)
{
    EXPECT_FALSE(moveStem(source, root.getChildFile("no-such-folder/1 - low.flac")));
    EXPECT_TRUE(source.existsAsFile());
}

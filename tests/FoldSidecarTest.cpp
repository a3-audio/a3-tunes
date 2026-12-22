// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
// `a3tunes fold`: the rig's sidecars of a library folded into their .a3mkv files from the files alone, with the
// FOLD button's checks (lock, stamps, bytes, backup, read-back, set aside by a rename, nothing deleted).
#include "FileLock.h"
#include "FoldedInCache.h"
#include "FoldSidecar.h"
#include "ui/TinyA3mkv.h"

#include <a3t/Reader.h>
#include <a3t/Sidecar.h>
#include <a3t/Writer.h>

#include <gtest/gtest.h>

#include <cstdlib>
#include <map>
#include <sstream>

namespace
{
juce::MemoryBlock bytesOf(const juce::File& file)
{
    juce::MemoryBlock block;
    if (file.existsAsFile())
        file.loadFileAsData(block);
    return block;
}

// Every file below `dir` with its bytes: a lock or a set-aside file would show here (they lie in the cache).
std::map<juce::String, juce::MemoryBlock> snapshotOf(const juce::File& dir)
{
    std::map<juce::String, juce::MemoryBlock> files;
    for (const auto& f : dir.findChildFiles(juce::File::findFiles, true))
        files[f.getRelativePathFrom(dir)] = bytesOf(f);
    return files;
}

// The sidecars of the sets below `dir` a fold moved into the cache.
juce::Array<juce::File> setAsideIn(const juce::File& dir)
{
    return foldedincache::sidecarsFoldedFrom(dir);
}

const std::vector<a3t::Event> rigEvents{tiny::shot(0, 6.0), tiny::shot(2, 10.0)};

a3t::Sidecar rigSidecarFor(const juce::File& file)
{
    const auto data = a3t::openTrack(file).data;
    a3t::Sidecar sidecar;
    sidecar.basedOnUuid = data.uuid;
    sidecar.basedOnRevision = data.revision;
    sidecar.events = rigEvents;
    return sidecar;
}

// A set with the file's own shot and, when asked, the rig's sidecar beside it.
juce::File setIn(const juce::File& dir, const juce::String& name, bool withSidecar)
{
    tiny::Spec spec;
    spec.events = {tiny::shot(1, 2.0)};
    const auto file = tiny::write(dir, name, spec);
    if (withSidecar)
        EXPECT_TRUE(a3t::saveSidecar(a3t::sidecarFileFor(file), rigSidecarFor(file)));
    return file;
}

std::vector<a3t::Event> sorted(std::vector<a3t::Event> events)
{
    a3t::sortEvents(events);
    return events;
}

int runFold(const juce::StringArray& args, std::string& out, std::string& err)
{
    std::ostringstream o, e;
    const auto code = fold::run(args, o, e);
    out = o.str();
    err = e.str();
    return code;
}
} // namespace

TEST(FoldSidecar, FoldsTheOverlaysEventsIntoTheFileAndSetsTheSidecarAside)
{
    tiny::TempDir temp;
    const auto file = setIn(temp.dir, "set", true);
    const auto sidecarBytes = bytesOf(a3t::sidecarFileFor(file));
    const auto revision = a3t::openTrack(file).data.revision;

    const auto result = fold::foldSet(file);
    ASSERT_EQ(result.kind, fold::Kind::folded) << result.text;

    const auto after = a3t::openTrack(file);
    ASSERT_EQ(after.status, a3t::Status::ok);
    EXPECT_EQ(after.data.events, sorted(rigEvents)) << "the sidecar's events, which the overlay shows";
    EXPECT_EQ(after.data.revision, revision + 1);
    EXPECT_TRUE(a3t::verifyTrack(file).ok);
    EXPECT_FALSE(a3t::sidecarFileFor(file).exists());
    const auto aside = setAsideIn(temp.dir);
    ASSERT_EQ(aside.size(), 1);
    EXPECT_EQ(result.setAside, aside[0]);
    EXPECT_EQ(aside[0].getParentDirectory(), a3t::cacheDir().getChildFile("folded"));
    EXPECT_EQ(bytesOf(aside[0]), sidecarBytes) << "moved, not rewritten";
    EXPECT_EQ(foldedincache::namesBelow(temp.dir), juce::StringArray("set.a3mkv"))
        << "the library holds the set alone: no sidecar, no .folded-, no backup, no lock";
}

TEST(FoldSidecar, ASetWithoutASidecarHasNothingToFold)
{
    tiny::TempDir temp;
    const auto file = setIn(temp.dir, "set", false);
    const auto before = snapshotOf(temp.dir);

    const auto result = fold::foldSet(file);
    EXPECT_EQ(result.kind, fold::Kind::nothing);
    EXPECT_TRUE(result.text.contains("nothing to fold")) << result.text;
    EXPECT_EQ(snapshotOf(temp.dir), before);
}

TEST(FoldSidecar, ASidecarTunesDoesNotTouchIsRefusedWithItsReason)
{
    tiny::TempDir temp;
    const auto file = setIn(temp.dir, "set", false);
    ASSERT_TRUE(a3t::sidecarFileFor(file).replaceWithText("{ \"version\": 99 }"));
    const auto before = snapshotOf(temp.dir);

    const auto result = fold::foldSet(file);
    EXPECT_EQ(result.kind, fold::Kind::refused);
    EXPECT_TRUE(result.text.contains("does not touch")) << result.text;
    EXPECT_TRUE(result.text.contains("newer")) << result.text;
    EXPECT_EQ(snapshotOf(temp.dir), before);
}

TEST(FoldSidecar, ASidecarWithKeysThisTunesCannotCarryIsRefused)
{
    tiny::TempDir temp;
    const auto file = setIn(temp.dir, "set", false);
    auto sidecar = rigSidecarFor(file);
    auto* extra = new juce::DynamicObject();
    extra->setProperty("futureSection", 1);
    sidecar.extra = juce::var(extra);
    ASSERT_TRUE(a3t::saveSidecar(a3t::sidecarFileFor(file), sidecar));
    const auto before = snapshotOf(temp.dir);

    const auto result = fold::foldSet(file);
    EXPECT_EQ(result.kind, fold::Kind::refused);
    EXPECT_TRUE(result.text.contains("futureSection")) << result.text;
    EXPECT_EQ(snapshotOf(temp.dir), before);
}

TEST(FoldSidecar, ALockedSetIsRefusedAndNothingIsWritten)
{
    tiny::TempDir temp;
    const auto file = setIn(temp.dir, "set", true);
    FileLock other(a3t::lockPathFor(file));
    ASSERT_EQ(other.tryAcquire(), FileLock::Result::acquired);
    const auto before = snapshotOf(temp.dir);

    const auto result = fold::foldSet(file);
    EXPECT_EQ(result.kind, fold::Kind::refused);
    EXPECT_TRUE(result.text.contains("being written")) << result.text;
    EXPECT_EQ(snapshotOf(temp.dir), before);
}

TEST(FoldSidecar, ASidecarTheRigWritesDuringTheFoldPutsTheFileBack)
{
    tiny::TempDir temp;
    const auto file = setIn(temp.dir, "set", true);
    const auto sidecarFile = a3t::sidecarFileFor(file);
    const auto fileBefore = bytesOf(file);
    auto newer = rigSidecarFor(file);
    newer.events->push_back(tiny::shot(3, 20.0));

    FoldSteps steps;
    steps.rewrite = [&](const juce::File& target, const a3t::A3tData& data) {
        EXPECT_TRUE(a3t::saveSidecar(sidecarFile, newer)); // the rig, while the fold writes
        return a3t::rewriteMetadataWhole(target, data);
    };
    const auto result = fold::foldSet(file, false, steps);
    EXPECT_EQ(result.kind, fold::Kind::refused) << result.text;
    EXPECT_TRUE(result.text.contains("during the fold")) << result.text;
    EXPECT_EQ(bytesOf(file), fileBefore) << "the file is put back";
    ASSERT_TRUE(sidecarFile.existsAsFile());
    EXPECT_EQ(a3t::loadSidecar(sidecarFile).sidecar.events, newer.events) << "the rig's newer sidecar stays";
    EXPECT_TRUE(setAsideIn(temp.dir).isEmpty());
}

TEST(FoldSidecar, AFailedRewriteIsAFailureAndLeavesTheSetAsItWas)
{
    tiny::TempDir temp;
    const auto file = setIn(temp.dir, "set", true);
    const auto before = snapshotOf(temp.dir);
    FoldSteps steps;
    steps.rewrite = [](const juce::File&, const a3t::A3tData&) { return a3t::WriteResult{false, "injected"}; };

    const auto result = fold::foldSet(file, false, steps);
    EXPECT_EQ(result.kind, fold::Kind::failed) << result.text;
    EXPECT_TRUE(result.text.contains("as they were")) << result.text;
    EXPECT_EQ(snapshotOf(temp.dir), before);
}

TEST(FoldSidecar, ADryRunWritesNothingAndSaysItWouldFold)
{
    tiny::TempDir temp;
    const auto file = setIn(temp.dir, "set", true);
    const auto before = snapshotOf(temp.dir);
    const auto namesBefore = temp.dir.findChildFiles(juce::File::findFilesAndDirectories, true).size();

    const auto result = fold::foldSet(file, true);
    EXPECT_EQ(result.kind, fold::Kind::wouldFold) << result.text;
    EXPECT_EQ(snapshotOf(temp.dir), before);
    EXPECT_EQ(temp.dir.findChildFiles(juce::File::findFilesAndDirectories, true).size(), namesBefore)
        << "not even a lock file";
}

TEST(FoldSidecar, TheCommandScansFoldersRecursivelyAndCounts)
{
    tiny::TempDir temp;
    const auto sub = temp.dir.getChildFile("Cybercity");
    ASSERT_TRUE(sub.createDirectory());
    const auto deep = sub.getChildFile("deeper");
    ASSERT_TRUE(deep.createDirectory());
    setIn(sub, "Folds", true);
    setIn(deep, "AlsoFolds", true);
    setIn(sub, "Plain", false);
    const auto untouched = setIn(deep, "Newer", false);
    ASSERT_TRUE(a3t::sidecarFileFor(untouched).replaceWithText("{ \"version\": 99 }"));

    std::string out, err;
    EXPECT_EQ(runFold(juce::StringArray(temp.dir.getFullPathName()), out, err), 0)
        << "a refusal for a reason is no failure\n" << out << err;
    EXPECT_NE(out.find("folded"), std::string::npos) << out;
    EXPECT_NE(out.find("Plain.a3mkv"), std::string::npos) << out;
    EXPECT_NE(out.find("Newer.a3mkv"), std::string::npos) << out;
    EXPECT_NE(out.find("sets: 4, folded: 2, nothing to fold: 1, refused: 1, failed: 0"), std::string::npos) << out;
    EXPECT_EQ(setAsideIn(temp.dir).size(), 2);
    juce::StringArray library{"Cybercity", "Cybercity/deeper", "Cybercity/deeper/AlsoFolds.a3mkv",
                              "Cybercity/deeper/Newer.a3events.json", "Cybercity/deeper/Newer.a3mkv",
                              "Cybercity/Folds.a3mkv", "Cybercity/Plain.a3mkv"};
    library.sort(false);
    EXPECT_EQ(foldedincache::namesBelow(temp.dir), library) << "only the refused set keeps the sidecar it had";
}

TEST(FoldSidecar, TheCommandsDryRunWritesNothing)
{
    tiny::TempDir temp;
    const auto file = setIn(temp.dir, "set", true);
    setIn(temp.dir, "plain", false);
    const auto before = snapshotOf(temp.dir);

    std::string out, err;
    EXPECT_EQ(runFold(juce::StringArray(temp.dir.getFullPathName(), "--dry-run"), out, err), 0) << out << err;
    EXPECT_NE(out.find("would fold"), std::string::npos) << out;
    EXPECT_NE(out.find("sets: 2, would fold: 1, nothing to fold: 1, refused: 0, failed: 0"), std::string::npos) << out;
    EXPECT_EQ(snapshotOf(temp.dir), before);
    EXPECT_TRUE(a3t::sidecarFileFor(file).existsAsFile());
}

TEST(FoldSidecar, TheCommandFailsWhenASetFailsOrAPathIsNoSet)
{
    tiny::TempDir temp;
    const auto broken = temp.dir.getChildFile("broken.a3mkv");
    ASSERT_TRUE(broken.replaceWithText("not a matroska file"));
    ASSERT_TRUE(a3t::sidecarFileFor(broken).replaceWithText("{}"));

    std::string out, err;
    EXPECT_EQ(runFold(juce::StringArray(broken.getFullPathName()), out, err), 2) << out << err;
    EXPECT_NE(out.find("failed: 1"), std::string::npos) << out;
    EXPECT_EQ(runFold(juce::StringArray("/no/such/place"), out, err), 2);
    EXPECT_EQ(runFold({}, out, err), 2);
    EXPECT_EQ(runFold(juce::StringArray(temp.dir.getFullPathName(), "--force"), out, err), 2) << "an unknown option";
}

// ---- writeInto: the fold's route for a set without a rig sidecar ----

namespace
{
const std::vector<a3t::Event> newEvents{tiny::shot(0, 4.0), tiny::shot(3, 12.0)};

fold::Change putNewEvents()
{
    return [](a3t::A3tData& data, int revision) { return setwrite::putEvents(data, newEvents, revision); };
}

juce::Array<juce::File> leftBehindIn(const juce::File& dir)
{
    return dir.findChildFiles(juce::File::findFiles, true, "*backup*");
}
} // namespace

TEST(WriteInto, ASetWithoutASidecarGetsTheChangeInsideTheFileAndNoSidecar)
{
    tiny::TempDir temp;
    const auto file = setIn(temp.dir, "set", false);
    const auto revision = a3t::openTrack(file).data.revision;
    const auto base = fold::baseOf(file);
    ASSERT_TRUE(base.has_value());

    const auto result = fold::writeInto(*base, putNewEvents());
    ASSERT_EQ(result.kind, fold::Kind::written) << result.text;
    const auto after = a3t::openTrack(file);
    EXPECT_EQ(after.data.events, sorted(newEvents));
    EXPECT_EQ(after.data.revision, revision + 1);
    EXPECT_TRUE(a3t::verifyTrack(file).ok);
    EXPECT_EQ(result.stamp, stampOf(file));
    EXPECT_FALSE(a3t::sidecarFileFor(file).exists());
    EXPECT_TRUE(leftBehindIn(temp.dir).isEmpty());
}

TEST(WriteInto, ASetWithARigSidecarIsRefusedAndNothingIsWritten)
{
    tiny::TempDir temp;
    const auto file = setIn(temp.dir, "set", true);
    const auto before = snapshotOf(temp.dir);

    const auto result = fold::writeInto(*fold::baseOf(file), putNewEvents());
    EXPECT_EQ(result.kind, fold::Kind::refused) << result.text;
    EXPECT_TRUE(result.text.contains("rig sidecar")) << result.text;
    EXPECT_EQ(snapshotOf(temp.dir), before);
}

TEST(WriteInto, ASidecarThatAppearedSinceTheSetWasReadRefusesTheWrite)
{
    tiny::TempDir temp;
    const auto file = setIn(temp.dir, "set", false);
    const auto base = fold::baseOf(file);
    ASSERT_TRUE(a3t::saveSidecar(a3t::sidecarFileFor(file), rigSidecarFor(file)));
    const auto before = snapshotOf(temp.dir);

    const auto result = fold::writeInto(*base, putNewEvents());
    EXPECT_EQ(result.kind, fold::Kind::refused) << result.text;
    EXPECT_EQ(snapshotOf(temp.dir), before);
}

TEST(WriteInto, AFileChangedSinceItWasReadIsRefused)
{
    tiny::TempDir temp;
    const auto file = setIn(temp.dir, "set", false);
    const auto base = fold::baseOf(file);
    auto other = a3t::openTrack(file).data;
    other.track.title = "changed by another";
    ASSERT_TRUE(a3t::rewriteMetadataWhole(file, other).ok);
    const auto before = snapshotOf(temp.dir);

    const auto result = fold::writeInto(*base, putNewEvents());
    EXPECT_EQ(result.kind, fold::Kind::refused) << result.text;
    EXPECT_TRUE(result.text.contains("changed on disk")) << result.text;
    EXPECT_EQ(snapshotOf(temp.dir), before);
}

TEST(WriteInto, AFailedRewriteOrReadBackPutsTheFileBack)
{
    tiny::TempDir temp;
    const auto file = setIn(temp.dir, "set", false);
    const auto before = snapshotOf(temp.dir);

    FoldSteps failing;
    failing.rewrite = [](const juce::File&, const a3t::A3tData&) { return a3t::WriteResult{false, "injected"}; };
    const auto rewriteFailed = fold::writeInto(*fold::baseOf(file), putNewEvents(), failing);
    EXPECT_EQ(rewriteFailed.kind, fold::Kind::failed) << rewriteFailed.text;
    EXPECT_TRUE(rewriteFailed.text.contains("as it was")) << rewriteFailed.text;
    EXPECT_EQ(snapshotOf(temp.dir), before);

    FoldSteps wrongReadBack;
    wrongReadBack.readBack = [](const juce::File&) { return a3t::OpenResult{}; };
    const auto readBackFailed = fold::writeInto(*fold::baseOf(file), putNewEvents(), wrongReadBack);
    EXPECT_EQ(readBackFailed.kind, fold::Kind::failed) << readBackFailed.text;
    EXPECT_TRUE(readBackFailed.text.contains("did not read back")) << readBackFailed.text;
    EXPECT_EQ(snapshotOf(temp.dir), before) << "the file is put back, no backup left";
}

TEST(WriteInto, ALockedSetIsRefused)
{
    tiny::TempDir temp;
    const auto file = setIn(temp.dir, "set", false);
    FileLock other(a3t::lockPathFor(file));
    ASSERT_EQ(other.tryAcquire(), FileLock::Result::acquired);
    const auto before = snapshotOf(temp.dir);

    const auto result = fold::writeInto(*fold::baseOf(file), putNewEvents());
    EXPECT_EQ(result.kind, fold::Kind::refused) << result.text;
    EXPECT_TRUE(result.text.contains("being written")) << result.text;
    EXPECT_EQ(snapshotOf(temp.dir), before);
}

// Without the cache folder there is no lock outside the library: the write is refused, and no lock lands beside the set.
TEST(WriteInto, IsRefusedWhenTheLockCannotBeTakenOutsideTheLibrary)
{
    tiny::TempDir temp;
    const auto file = setIn(temp.dir, "set", false);
    const auto base = fold::baseOf(file);
    ASSERT_TRUE(base.has_value());
    const auto before = snapshotOf(temp.dir);
    const auto blocker = temp.dir.getSiblingFile(temp.dir.getFileName() + "-not-a-folder");
    ASSERT_TRUE(blocker.replaceWithText("a file where the cache would be"));
    const auto old = juce::SystemStats::getEnvironmentVariable("A3_CACHE_DIR", {});
    setenv("A3_CACHE_DIR", blocker.getChildFile("a3").getFullPathName().toRawUTF8(), 1);
    const auto result = fold::writeInto(*base, putNewEvents());
    setenv("A3_CACHE_DIR", old.toRawUTF8(), 1);
    blocker.deleteFile();

    EXPECT_EQ(result.kind, fold::Kind::refused) << result.text;
    EXPECT_TRUE(result.text.contains("outside the library")) << result.text;
    EXPECT_EQ(snapshotOf(temp.dir), before) << "nothing written, no lock beside the set";
}

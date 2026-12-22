// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
// The stems' levels of an .a3mkv in the file itself (its levels.json), never beside it: the write (lock, the file still
// the one measured, way back, whole rewrite, read-back), the events run that measures them, and `a3tunes fold` taking
// in a <name>.a3analysis.json an earlier run left beside a set.
#include "A3mkvStemSet.h"
#include "EventsBatch.h"
#include "FileLock.h"
#include "FoldedInCache.h"
#include "FoldLevels.h"
#include "FoldSidecar.h"
#include "LevelsInFile.h"
#include "ui/TinyA3mkv.h"

#include <PrepareEvents.h>
#include <StemLevelsFile.h>
#include <TempoAnalysis.h>

#include <a3t/Reader.h>
#include <a3t/Sidecar.h>
#include <a3t/Writer.h>

#include <gtest/gtest.h>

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

juce::StringArray namesIn(const juce::File& dir)
{
    juce::StringArray names;
    for (const auto& [name, bytes] : snapshotOf(dir))
        names.add(name);
    return names;
}

// The levels files an earlier run left beside the sets below `dir` that a fold moved into the cache.
juce::Array<juce::File> setAsideIn(const juce::File& dir)
{
    juce::Array<juce::File> found;
    for (const auto& set : dir.findChildFiles(juce::File::findFiles, true, "*.a3mkv"))
        found.addArray(foldedincache::foldedFrom(stemlevels::besideFileFor(set)));
    return found;
}

StemSet setOf(const juce::File& file)
{
    return a3mkvStemSet(file, readA3mkvInfo(file));
}

eventrules::Windows someWindows()
{
    eventrules::Windows windows;
    for (size_t slot = 0; slot < 4; ++slot)
    {
        windows.level[slot] = {-12, -20, -3 - (int)slot};
        windows.bright[slot] = {-40, -41, -42};
    }
    return windows;
}

std::string documentFor(const juce::File& file)
{
    return stemlevels::documentFor(stemlevels::keyFor(setOf(file)), someWindows());
}

juce::String unchanged()
{
    return {};
}

// The levels file an earlier run left beside the set, under the key of the day (the file's name, size and time).
juce::File leaveLevelsBeside(const juce::File& file, const juce::String& key = {})
{
    const auto set = setOf(file);
    const auto beside = stemlevels::besideFileFor(set.firstFile());
    EXPECT_TRUE(stemlevels::write(beside, key.isNotEmpty() ? key : AnalysisCache::keyFor(set), someWindows()));
    return beside;
}

void rewriteTitle(const juce::File& file, const juce::String& title)
{
    auto data = a3t::openTrack(file).data;
    data.track.title = title;
    const auto result = a3t::rewriteMetadata(file, data);
    ASSERT_TRUE(result.ok) << result.error;
}

prepareevents::Options rulesV3()
{
    prepareevents::Options options;
    options.rules = eventrules::RuleSet::v3;
    return options;
}

int runFold(const juce::StringArray& args, std::string& out, std::string& err)
{
    std::ostringstream o, e;
    const auto code = fold::run(args, o, e);
    out = o.str();
    err = e.str();
    return code;
}

a3t::Sidecar rigSidecarFor(const juce::File& file)
{
    const auto data = a3t::openTrack(file).data;
    a3t::Sidecar sidecar;
    sidecar.basedOnUuid = data.uuid;
    sidecar.basedOnRevision = data.revision;
    sidecar.events = std::vector<a3t::Event>{tiny::shot(0, 6.0)};
    return sidecar;
}
} // namespace

// ---- the write ----

TEST(LevelsInFile, StoreWritesTheDocumentIntoTheFileAndChangesNothingElse)
{
    tiny::TempDir temp;
    const auto file = tiny::write(temp.dir, "set");
    const auto before = a3t::openTrack(file).data;
    const auto document = documentFor(file);

    const auto why = levelsinfile::store(file, document, unchanged);
    ASSERT_TRUE(why.isEmpty()) << why;
    EXPECT_EQ(a3t::readLevels(file), juce::String(document));
    auto expected = before;
    expected.analysis.levels = a3t::AttachmentRef{a3t::levelsAttachment, a3t::levelsVersion, {}};
    EXPECT_EQ(a3t::openTrack(file).data, expected) << "a3t.json as it was, revision included";
    ASSERT_TRUE(stemlevels::read(setOf(file)).has_value());
    EXPECT_EQ(stemlevels::read(setOf(file))->level, someWindows().level);
    EXPECT_EQ(namesIn(temp.dir), juce::StringArray("set.a3mkv")) << "no way back left, nothing beside it";
    EXPECT_TRUE(a3t::verifyTrack(file).ok);
}

TEST(LevelsInFile, AFileThatIsNoLongerTheOneMeasuredIsNotWritten)
{
    tiny::TempDir temp;
    const auto file = tiny::write(temp.dir, "set");
    const auto before = snapshotOf(temp.dir);

    const auto why = levelsinfile::store(file, documentFor(file), [] { return juce::String("changed on disk"); });
    EXPECT_TRUE(why.contains("changed on disk")) << why;
    EXPECT_EQ(snapshotOf(temp.dir), before);
}

TEST(LevelsInFile, ALockedSetIsRefusedAndNothingIsWritten)
{
    tiny::TempDir temp;
    const auto file = tiny::write(temp.dir, "set");
    FileLock other(a3t::lockPathFor(file));
    ASSERT_EQ(other.tryAcquire(), FileLock::Result::acquired);
    const auto before = snapshotOf(temp.dir);

    const auto why = levelsinfile::store(file, documentFor(file), unchanged);
    EXPECT_TRUE(why.contains("being written")) << why;
    EXPECT_EQ(snapshotOf(temp.dir), before);
}

TEST(LevelsInFile, AFailedRewriteOrReadBackPutsTheFileBack)
{
    tiny::TempDir temp;
    const auto file = tiny::write(temp.dir, "set");
    const auto before = snapshotOf(temp.dir);

    levelsinfile::Steps failing;
    failing.rewrite = [](const juce::File&, const a3t::A3tData&, const a3t::AnalysisAttachments&) {
        return a3t::WriteResult{false, "injected"};
    };
    auto why = levelsinfile::store(file, documentFor(file), unchanged, failing);
    EXPECT_TRUE(why.contains("injected")) << why;
    EXPECT_TRUE(why.contains("as it was")) << why;
    EXPECT_EQ(snapshotOf(temp.dir), before);

    levelsinfile::Steps lying;
    lying.readBack = [](const juce::File&) { return std::optional<juce::String>(); };
    why = levelsinfile::store(file, documentFor(file), unchanged, lying);
    EXPECT_TRUE(why.contains("read back")) << why;
    EXPECT_EQ(snapshotOf(temp.dir), before) << "the rewritten file is put back, the way back gone";
}

// ---- with the events' own write into the file ----

fold::Change oneShot()
{
    return [](a3t::A3tData& data, int revision) { return setwrite::putEvents(data, {tiny::shot(1, 4.0)}, revision); };
}

// The events go into the file by a whole rewrite anyway: the levels measured for them ride along, one rewrite, not two.
TEST(LevelsInFile, TheEventsWriteIntoTheFileCarriesTheLevelsInTheSameRewrite)
{
    tiny::TempDir temp;
    const auto file = tiny::write(temp.dir, "set");
    const auto revision = a3t::openTrack(file).data.revision;
    const auto document = juce::String(documentFor(file));
    int rewrites = 0;
    FoldSteps counting;
    counting.rewrite = [&rewrites](const juce::File& f, const a3t::A3tData& d) {
        ++rewrites;
        return a3t::rewriteMetadataWhole(f, d);
    };
    counting.rewriteWith = [&rewrites](const juce::File& f, const a3t::A3tData& d, const a3t::AnalysisAttachments& a) {
        ++rewrites;
        return a3t::rewriteMetadataWholeWith(f, d, a);
    };

    const auto result = fold::writeInto(*fold::baseOf(file), oneShot(), counting, document);
    ASSERT_EQ(result.kind, fold::Kind::written) << result.text;
    EXPECT_EQ(rewrites, 1);
    EXPECT_EQ(a3t::readLevels(file), document);
    const auto after = a3t::openTrack(file).data;
    EXPECT_EQ(after.events.size(), 1u);
    EXPECT_EQ(after.revision, revision + 1);
    EXPECT_TRUE(after.analysis.levels.has_value());
    EXPECT_EQ(result.stamp, stampOf(file));
    EXPECT_EQ(namesIn(temp.dir), juce::StringArray("set.a3mkv")) << "no way back left, nothing beside it";
    EXPECT_TRUE(a3t::verifyTrack(file).ok);
}

TEST(LevelsInFile, AFailedRewriteWithTheLevelsPutsTheFileBackWithoutEither)
{
    tiny::TempDir temp;
    const auto file = tiny::write(temp.dir, "set");
    const auto before = snapshotOf(temp.dir);
    FoldSteps failing;
    failing.rewriteWith = [](const juce::File&, const a3t::A3tData&, const a3t::AnalysisAttachments&) {
        return a3t::WriteResult{false, "injected"};
    };

    const auto result = fold::writeInto(*fold::baseOf(file), oneShot(), failing, juce::String(documentFor(file)));
    EXPECT_EQ(result.kind, fold::Kind::failed) << result.text;
    EXPECT_TRUE(result.text.contains("as it was")) << result.text;
    EXPECT_EQ(snapshotOf(temp.dir), before);
    EXPECT_FALSE(a3t::readLevels(file).has_value());
}

// ---- what a preparation measures ----

TEST(LevelsInFile, ThePreparationMeasuresAndTheLevelsAreStoredOnlyAfterwards)
{
    tiny::TempDir temp;
    const auto file = tiny::write(temp.dir, "set");
    const auto set = setOf(file);
    juce::AudioFormatManager formats;
    formats.registerBasicFormats();
    const auto before = bytesOf(file);

    levelsinfile::Deferred levels(set);
    auto options = rulesV3();
    options.storeA3mkvLevels = levels.writer();
    const auto prepared = prepareevents::prepareShots(set, BeatGrid{120.0, 0.5}, "set", {}, options, formats);
    ASSERT_EQ(prepared.verdict, prepareevents::Verdict::ready) << prepared.message;
    EXPECT_TRUE(levels.holdsLevels());
    EXPECT_EQ(bytesOf(file), before) << "nothing is written while the set is prepared";

    const auto why = levels.store();
    ASSERT_TRUE(why.isEmpty()) << why;
    EXPECT_TRUE(stemlevels::read(set).has_value());
    EXPECT_FALSE(stemlevels::fileFor(set).exists());
    EXPECT_FALSE(prepareevents::prepareShots(set, BeatGrid{120.0, 0.5}, "set", {}, rulesV3(), formats).levelsDecoded)
        << "the next preparation reads them from the file";
}

TEST(LevelsInFile, LevelsOfAudioTheFileNoLongerHoldsAreNotStored)
{
    tiny::TempDir temp;
    const auto file = tiny::write(temp.dir, "set");
    const auto set = setOf(file);
    levelsinfile::Deferred levels(set);
    ASSERT_TRUE(levels.writer()(file, documentFor(file)).isEmpty());

    tiny::Spec other;
    other.silent = true; // other stems under the same name, written while the levels were measured
    ASSERT_TRUE(file.deleteFile());
    tiny::write(temp.dir, "set", other);
    const auto why = levels.store();
    EXPECT_TRUE(why.contains("other audio")) << why;
    EXPECT_FALSE(a3t::readLevels(file).has_value());
}

TEST(LevelsInFile, AnEventsRunStoresTheLevelsInTheFileAndAReRunReadsThem)
{
    tiny::TempDir temp;
    const auto file = tiny::write(temp.dir, "set");
    juce::AudioFormatManager formats;
    formats.registerBasicFormats();

    const auto first = eventsbatch::prepareA3mkvFile(file, rulesV3(), formats, {});
    EXPECT_EQ(eventsbatch::groupOf(first.outcome), eventsbatch::Group::done) << first.line;
    EXPECT_FALSE(first.line.contains("levels not stored")) << first.line;
    EXPECT_TRUE(stemlevels::read(setOf(file)).has_value()) << "in the file";
    EXPECT_FALSE(stemlevels::besideFileFor(file).exists()) << "never beside it";

    const auto stored = bytesOf(file);
    const auto again = eventsbatch::prepareA3mkvFile(file, rulesV3(), formats, {});
    EXPECT_EQ(eventsbatch::groupOf(again.outcome), eventsbatch::Group::done) << again.line;
    EXPECT_EQ(bytesOf(file), stored) << "read from the file, not measured and written again";
}

TEST(LevelsInFile, AnEventsDryRunOrRulesThatNeedNoLevelsStoreNothing)
{
    tiny::TempDir temp;
    const auto file = tiny::write(temp.dir, "set");
    juce::AudioFormatManager formats;
    formats.registerBasicFormats();
    const auto before = snapshotOf(temp.dir);

    auto dryRun = rulesV3();
    dryRun.dryRun = true;
    eventsbatch::prepareA3mkvFile(file, dryRun, formats, {});
    EXPECT_EQ(snapshotOf(temp.dir), before);

    auto v1 = rulesV3();
    v1.rules = eventrules::RuleSet::v1;
    eventsbatch::prepareA3mkvFile(file, v1, formats, {});
    EXPECT_FALSE(a3t::readLevels(file).has_value());
    EXPECT_FALSE(stemlevels::besideFileFor(file).exists());
}

// ---- a3tunes fold: the levels file beside a set ----

TEST(FoldLevels, AMatchingLevelsFileGoesIntoTheFileAndIsSetAside)
{
    tiny::TempDir temp;
    const auto file = tiny::write(temp.dir, "set");
    const auto beside = leaveLevelsBeside(file);
    const auto besideBytes = bytesOf(beside);

    const auto result = foldlevels::foldLevels(file);
    ASSERT_EQ(result.kind, foldlevels::Kind::folded) << result.text;
    ASSERT_TRUE(stemlevels::read(setOf(file)).has_value());
    EXPECT_EQ(stemlevels::read(setOf(file))->level, someWindows().level);
    EXPECT_FALSE(beside.exists());
    ASSERT_EQ(setAsideIn(temp.dir).size(), 1);
    EXPECT_EQ(result.setAside, setAsideIn(temp.dir)[0]);
    EXPECT_TRUE(result.setAside.getFileName().contains("-set.a3analysis.json.folded-")) << result.setAside.getFileName();
    EXPECT_EQ(result.setAside.getParentDirectory(), a3t::cacheDir().getChildFile("folded"));
    EXPECT_EQ(bytesOf(result.setAside), besideBytes) << "moved, not rewritten";
    EXPECT_EQ(namesIn(temp.dir), juce::StringArray("set.a3mkv")) << "the library holds the set alone";
    EXPECT_TRUE(a3t::verifyTrack(file).ok);
}

TEST(FoldLevels, ALevelsFileOfAnotherKeyIsReportedAndLeft)
{
    tiny::TempDir temp;
    const auto file = tiny::write(temp.dir, "set");
    leaveLevelsBeside(file, "0123456789abcdef");
    const auto before = snapshotOf(temp.dir);

    const auto result = foldlevels::foldLevels(file);
    EXPECT_EQ(result.kind, foldlevels::Kind::mismatch) << result.text;
    EXPECT_TRUE(result.text.contains("does not match")) << result.text;
    EXPECT_EQ(snapshotOf(temp.dir), before);
}

TEST(FoldLevels, ALevelsFileWrittenBeforeTheFileWasRewrittenNoLongerMatches)
{
    tiny::TempDir temp;
    const auto file = tiny::write(temp.dir, "set");
    leaveLevelsBeside(file);
    juce::Thread::sleep(1100); // the key holds the file's time in whole seconds
    rewriteTitle(file, "Analysed later");
    const auto before = snapshotOf(temp.dir);

    EXPECT_EQ(foldlevels::foldLevels(file).kind, foldlevels::Kind::mismatch);
    EXPECT_EQ(snapshotOf(temp.dir), before);
}

TEST(FoldLevels, ADryRunWritesNothingNotEvenALock)
{
    tiny::TempDir temp;
    const auto file = tiny::write(temp.dir, "set");
    leaveLevelsBeside(file);
    const auto before = snapshotOf(temp.dir);
    const auto names = temp.dir.findChildFiles(juce::File::findFilesAndDirectories, true).size();

    EXPECT_EQ(foldlevels::foldLevels(file, true).kind, foldlevels::Kind::wouldFold);
    EXPECT_EQ(snapshotOf(temp.dir), before);
    EXPECT_EQ(temp.dir.findChildFiles(juce::File::findFilesAndDirectories, true).size(), names);
}

TEST(FoldLevels, AFailedWriteLeavesTheFileAndTheLevelsFileAsTheyWere)
{
    tiny::TempDir temp;
    const auto file = tiny::write(temp.dir, "set");
    leaveLevelsBeside(file);
    const auto before = snapshotOf(temp.dir);
    levelsinfile::Steps failing;
    failing.rewrite = [](const juce::File&, const a3t::A3tData&, const a3t::AnalysisAttachments&) {
        return a3t::WriteResult{false, "injected"};
    };

    const auto result = foldlevels::foldLevels(file, false, failing);
    EXPECT_EQ(result.kind, foldlevels::Kind::failed) << result.text;
    EXPECT_EQ(snapshotOf(temp.dir), before);
}

TEST(FoldLevels, AFileThatHoldsItsOwnLevelsKeepsThem)
{
    tiny::TempDir temp;
    const auto file = tiny::write(temp.dir, "set");
    auto own = someWindows();
    own.level[0] = {-1, -1, -1};
    ASSERT_TRUE(levelsinfile::store(file, stemlevels::documentFor(stemlevels::keyFor(setOf(file)), own), unchanged)
                    .isEmpty());
    const auto stored = bytesOf(file);
    leaveLevelsBeside(file);

    const auto result = foldlevels::foldLevels(file);
    EXPECT_EQ(result.kind, foldlevels::Kind::folded) << result.text;
    EXPECT_EQ(bytesOf(file), stored);
    EXPECT_EQ(stemlevels::read(setOf(file))->level, own.level);
    EXPECT_EQ(setAsideIn(temp.dir).size(), 1);
}

TEST(FoldLevels, ASetWithoutALevelsFileHasNothingToFold)
{
    tiny::TempDir temp;
    const auto file = tiny::write(temp.dir, "set");
    EXPECT_EQ(foldlevels::foldLevels(file).kind, foldlevels::Kind::nothing);
}

TEST(FoldLevels, TheCommandFoldsTheLevelsBeforeTheSidecarAndCountsThem)
{
    tiny::TempDir temp;
    const auto withBoth = tiny::write(temp.dir, "both");
    leaveLevelsBeside(withBoth);
    ASSERT_TRUE(a3t::saveSidecar(a3t::sidecarFileFor(withBoth), rigSidecarFor(withBoth)));
    const auto stale = tiny::write(temp.dir, "stale");
    leaveLevelsBeside(stale, "0123456789abcdef");
    tiny::write(temp.dir, "plain");

    std::string out, err;
    EXPECT_EQ(runFold(juce::StringArray(temp.dir.getFullPathName()), out, err), 0) << out << err;
    EXPECT_NE(out.find("levels folded  " + withBoth.getFullPathName().toStdString()), std::string::npos) << out;
    EXPECT_NE(out.find("levels mismatch  " + stale.getFullPathName().toStdString()), std::string::npos) << out;
    EXPECT_NE(out.find("sets: 3, folded: 1, nothing to fold: 2, refused: 0, failed: 0"), std::string::npos) << out;
    EXPECT_NE(out.find("levels files: 2, folded: 1, mismatch (left): 1, failed: 0"), std::string::npos) << out;
    EXPECT_TRUE(stemlevels::read(setOf(withBoth)).has_value());
    EXPECT_EQ(a3t::openTrack(withBoth).data.events, rigSidecarFor(withBoth).events.value()) << "the sidecar folded too";
    EXPECT_TRUE(stemlevels::besideFileFor(stale).existsAsFile()) << "a mismatch is left where it is";
}

TEST(FoldLevels, TheCommandsDryRunWritesNothing)
{
    tiny::TempDir temp;
    const auto file = tiny::write(temp.dir, "set");
    leaveLevelsBeside(file);
    const auto before = snapshotOf(temp.dir);

    std::string out, err;
    EXPECT_EQ(runFold(juce::StringArray(temp.dir.getFullPathName(), "--dry-run"), out, err), 0) << out << err;
    EXPECT_NE(out.find("levels would fold"), std::string::npos) << out;
    EXPECT_NE(out.find("levels files: 1, would fold: 1, mismatch (left): 0, failed: 0"), std::string::npos) << out;
    EXPECT_EQ(snapshotOf(temp.dir), before);
}

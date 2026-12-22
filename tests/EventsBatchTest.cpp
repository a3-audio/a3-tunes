// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "A3mkvStemSet.h"
#include "AnalyzeStore.h"
#include "EventsBatch.h"
#include "FileLock.h"
#include "LevelsInFile.h"
#include "Options.h"
#include "TestAudio.h"
#include "ui/TinyA3mkv.h"

#include "A3tAdapter.h"
#include "EventRules/RuleConstants.h"
#include "StemEventsFile.h"
#include "StemLevelsFile.h"

#include <a3t/Cache.h>
#include <a3t/Reader.h>
#include <a3t/Sidecar.h>
#include <a3t/Writer.h>

#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <csignal>
#include <map>
#include <sstream>

#include <sys/wait.h>
#include <unistd.h>

namespace
{
constexpr double grooveSeconds = 20.0;
constexpr double grooveBpm = 120.0;
constexpr double grooveFirstBeat = 0.25; // testaudio::groove's
const char* const labels[] = {"drums", "bass", "other", "vocals"};

using Sample = std::function<float(int slot, double seconds)>;

Sample groove()
{
    return [](int slot, double t) { return testaudio::groove(slot, t); };
}

Sample silence()
{
    return [](int, double) { return 0.0f; };
}

bool writeStem(const juce::File& file, int slot, double seconds, const Sample& sample)
{
    const testaudio::Format format;
    return testaudio::write(file, seconds, format,
                            [&](int, juce::int64 i) { return sample(slot, (double)i / format.sampleRate); });
}

a3t::Event shotAt(int stem, double beat, a3t::Origin origin)
{
    auto e = tiny::shot(stem, beat);
    e.origin = origin;
    e.bars = 2.0;
    e.seed = 1234;
    return e;
}

a3t::Event positionAt(int stem, double beat)
{
    a3t::Event e;
    e.type = a3t::EventType::setpos;
    e.stem = stem;
    e.beat = beat;
    e.azimuth = 45.0;
    e.elevation = 10.0;
    e.origin = a3t::Origin::hand;
    return e;
}

std::vector<a3t::Event> sorted(std::vector<a3t::Event> events)
{
    a3t::sortEvents(events);
    return events;
}

std::vector<a3t::Event> asA3t(const std::vector<stemevents::Event>& events)
{
    std::vector<a3t::Event> out;
    for (const auto& e : events)
        out.push_back(a3tadapter::toA3tShot(e));
    return out;
}

int countOf(const std::string& text, const std::string& word)
{
    int n = 0;
    for (auto at = text.find(word); at != std::string::npos; at = text.find(word, at + word.size()))
        ++n;
    return n;
}

struct Library : ::testing::Test
{
    tiny::TempDir temp;
    juce::AudioFormatManager formats;
    std::string out, err;

    Library() { formats.registerBasicFormats(); }

    juce::File root() const { return temp.dir.getChildFile("lib"); }
    juce::File cacheFile() const { return temp.dir.getChildFile("analysis.xml"); }
    juce::File folder(const juce::String& below = "Artist/Album") const
    {
        const auto dir = root().getChildFile(below);
        dir.createDirectory();
        return dir;
    }

    // "<name> - N - <label>.flac", four slots, in Artist/Album.
    juce::File loose(const juce::String& name, double seconds = grooveSeconds, const Sample& sample = groove(),
                     const juce::String& below = "Artist/Album")
    {
        const auto dir = folder(below);
        for (int s = 0; s < 4; ++s)
            EXPECT_TRUE(writeStem(dir.getChildFile(name + " - " + juce::String(s + 1) + " - " + labels[s] + ".flac"), s,
                                  seconds, sample));
        return dir.getChildFile(name + " - 1 - drums.flac");
    }

    // An .a3mkv of the groove (or `sample`) with a3t's own writer; its grid is the groove's.
    juce::File a3mkv(const juce::String& name, const std::vector<a3t::Event>& events = {}, bool grid = true,
                     double seconds = grooveSeconds, const Sample& sample = groove(),
                     const juce::String& below = "Artist/Album", const juce::String& title = {})
    {
        const auto dir = folder(below);
        const auto sources = temp.dir.getChildFile("sources-" + juce::Uuid().toString());
        sources.createDirectory();
        a3t::WriteRequest request;
        const auto original = sources.getChildFile("original.flac");
        EXPECT_TRUE(writeStem(original, 0, seconds, [&](int, double t) {
            return 0.25f * (sample(0, t) + sample(1, t) + sample(2, t) + sample(3, t));
        }));
        request.original = original;
        for (int s = 0; s < 4; ++s)
        {
            const auto stem = sources.getChildFile("stem" + juce::String(s) + ".flac");
            EXPECT_TRUE(writeStem(stem, s, seconds, sample));
            request.stems.push_back(stem);
            request.data.stems[(size_t)s].label = labels[s];
        }
        request.data.uuid = a3t::newUuid();
        request.data.track.title = title.isNotEmpty() ? title : name;
        request.data.track.artist = "Artist";
        if (grid)
        {
            a3t::Grid g;
            g.bpm = grooveBpm;
            g.firstBeat = grooveFirstBeat;
            request.data.analysis.grid = g;
        }
        request.data.events = events;
        request.output = dir.getChildFile(name + ".a3mkv");
        const auto written = a3t::writeTrack(request);
        sources.deleteRecursively();
        EXPECT_TRUE(written.ok) << written.error;
        return request.output;
    }

    std::vector<StemSet> scan() { return StemSet::scanFolder(root(), formats); }

    StemSet setOf(const juce::File& firstFile)
    {
        for (const auto& set : scan())
            if (set.firstFile() == firstFile)
                return set;
        ADD_FAILURE() << "no set with " << firstFile.getFullPathName();
        return {};
    }

    // The grid StemDeck's analysis would have stored for the loose set of `firstFile`.
    void giveGrid(const juce::File& firstFile, double bpm = grooveBpm, double firstBeat = grooveFirstBeat)
    {
        AnalysisCache cache(cacheFile());
        BeatGrid grid;
        grid.bpm = bpm;
        grid.firstBeat = firstBeat;
        cache.store(setOf(firstFile), grid);
        cache.flush();
    }

    int run(std::vector<const char*> extra = {}, const std::function<bool()>& cancelled = [] { return false; })
    {
        juce::StringArray args;
        args.add(root().getFullPathName());
        args.add("--cache");
        args.add(cacheFile().getFullPathName());
        for (auto* a : extra)
            args.add(a);
        juce::String error;
        const auto options = parseEvents(args, error);
        EXPECT_TRUE(options.has_value()) << error;
        if (!options)
            return -1;
        std::ostringstream o, e;
        const auto code = prepareLibraryEvents(*options, cancelled, o, e);
        out = o.str();
        err = e.str();
        return code;
    }

    // What the rules give the set of `firstFile`, seeded after it, as the a3t format holds them.
    std::vector<a3t::Event> expected(const juce::File& firstFile, eventrules::RuleSet rules = eventrules::RuleSet::v3,
                                     const std::vector<eventrules::KeptSlot>& kept = {})
    {
        prepareevents::Options options;
        options.rules = rules;
        options.storeLevels = false;
        BeatGrid grid;
        grid.bpm = grooveBpm;
        grid.firstBeat = grooveFirstBeat;
        const auto prepared = prepareevents::prepareShots(setOf(firstFile), grid, prepareevents::seedNameFor(firstFile),
                                                          kept, options, formats);
        EXPECT_EQ(prepared.verdict, prepareevents::Verdict::ready) << prepared.message;
        std::vector<a3t::Event> events;
        for (const auto& shot : prepared.shots)
            events.push_back(prepareevents::toA3tEvent(shot));
        return sorted(events);
    }

    std::vector<a3t::Event> looseEvents(const juce::File& firstFile)
    {
        const auto loaded = stemevents::loadStrict(stemevents::fileFor(firstFile));
        EXPECT_EQ(loaded.status, stemevents::Status::ok);
        return sorted(asA3t(loaded.list.events()));
    }

    // The events a deck plays for the .a3mkv: its own, overlaid by its sidecar.
    static std::vector<a3t::Event> playedEvents(const juce::File& track)
    {
        const auto opened = a3t::openTrackWithSidecar(track);
        EXPECT_EQ(opened.status, a3t::Status::ok);
        return sorted(opened.data.events);
    }

    static std::vector<a3t::Event> ownEvents(const juce::File& track)
    {
        return sorted(a3t::openTrack(track).data.events);
    }

    // The events file the rig (StemDeck) keeps beside a loose set, still empty: a run writes into it, never makes one.
    void rigEventsFile(const juce::File& firstFile)
    {
        ASSERT_TRUE(stemevents::fileFor(firstFile).replaceWithText(R"({"version": 1, "events": []})"));
    }

    // The names below the set's folder, sorted.
    static juce::StringArray namesBeside(const juce::File& set)
    {
        juce::StringArray names;
        for (const auto& f : set.getParentDirectory().findChildFiles(juce::File::findFilesAndDirectories, false))
            names.add(f.getFileName());
        names.sort(false);
        return names;
    }

    void writeLooseEvents(const juce::File& firstFile, const std::vector<a3t::Event>& events)
    {
        stemevents::EventList list;
        for (const auto& e : events)
            list.add(a3tadapter::shotAsIs(e));
        ASSERT_TRUE(stemevents::save(stemevents::fileFor(firstFile), list));
    }

    // Every file under the temp dir, with its bytes.
    std::map<juce::String, juce::MemoryBlock> snapshot() const
    {
        std::map<juce::String, juce::MemoryBlock> files;
        for (const auto& entry : juce::RangedDirectoryIterator(temp.dir, true, "*", juce::File::findFiles))
        {
            juce::MemoryBlock bytes;
            entry.getFile().loadFileAsData(bytes);
            files[entry.getFile().getFullPathName()] = bytes;
        }
        return files;
    }

    static juce::String bytes(const juce::File& file) { return file.loadFileAsString(); }
};

bool hasPreparedShot(const std::vector<a3t::Event>& events)
{
    for (const auto& e : events)
        if (e.type == a3t::EventType::shot && e.origin == a3t::Origin::prepared)
            return true;
    return false;
}
} // namespace

// ---- loose sets: their events file, as stemdeck-prepare-events writes it ----

TEST_F(Library, ALooseSetWithTheRigsEventsFileGetsTheV3EventsInItAndItsLevelsInTheCache)
{
    const auto first = loose("Song");
    giveGrid(first);
    rigEventsFile(first);
    const auto names = namesBeside(first);

    EXPECT_EQ(run(), 0) << out << err;
    const auto events = looseEvents(first);
    ASSERT_FALSE(events.empty()) << "the groove moves something";
    EXPECT_EQ(events, expected(first));
    EXPECT_NE(out.find("Song: wrote Song - 1 - drums.a3events.json (0 hand kept, "), std::string::npos) << out;
    EXPECT_TRUE(stemlevels::fileFor(first).existsAsFile()) << "a rerun reads the levels from the cache";
    EXPECT_EQ(namesBeside(first), names) << "the stems and the rig's events file, and nothing else";
}

// A loose set's events would be a file beside it: none is made in the library. Only a file the rig made is written.
TEST_F(Library, ALooseSetWithoutAnEventsFileGetsNoneMadeInTheLibrary)
{
    const auto first = loose("Song");
    giveGrid(first);
    const auto before = snapshot();

    EXPECT_EQ(run(), 0) << out << err;
    EXPECT_EQ(snapshot(), before) << "no events file, no levels file beside the stems";
    EXPECT_NE(out.find("skipped Song: loose stems without an events file"), std::string::npos) << out;
    EXPECT_NE(out.find("skipped 1 (1 no events file)"), std::string::npos) << out;
}

TEST_F(Library, TheRulesOptionChoosesTheRuleSet)
{
    const auto first = loose("Song", 40.0); // v1 counts 16-bar phrases: 20 bars give it one
    giveGrid(first);
    rigEventsFile(first);

    EXPECT_EQ(run({"--rules", "v1"}), 0) << out << err;
    EXPECT_EQ(looseEvents(first), expected(first, eventrules::RuleSet::v1));
    EXPECT_NE(expected(first, eventrules::RuleSet::v1), expected(first, eventrules::RuleSet::v3));
}

TEST_F(Library, ALooseSetWithEventsIsKeptWithoutReplace)
{
    const auto first = loose("Song");
    giveGrid(first);
    writeLooseEvents(first, {shotAt(1, 8.0, a3t::Origin::prepared)});
    const auto before = bytes(stemevents::fileFor(first));

    EXPECT_EQ(run(), 0) << out << err;
    EXPECT_EQ(bytes(stemevents::fileFor(first)), before);
    EXPECT_NE(out.find("kept: Song already has events; use --replace to redo the prepared ones"), std::string::npos) << out;
    EXPECT_FALSE(stemlevels::fileFor(first).existsAsFile()) << "a kept set is not measured";
}

TEST_F(Library, ReplaceKeepsTheHandEventsOfALooseSetAndRedoesThePreparedOnes)
{
    const auto first = loose("Song");
    giveGrid(first);
    const auto hand = shotAt(2, 9.0, a3t::Origin::hand);
    writeLooseEvents(first, {hand, shotAt(1, 3.0, a3t::Origin::prepared)});

    EXPECT_EQ(run({"--replace"}), 0) << out << err;
    auto want = expected(first, eventrules::RuleSet::v3, {{2, 9.0}});
    want.push_back(a3tadapter::toA3tShot(a3tadapter::shotAsIs(hand)));
    EXPECT_EQ(looseEvents(first), sorted(want));
}

TEST_F(Library, AReplaceThatLeavesNoEventDeletesTheLooseEventsFile)
{
    const auto first = loose("Song", grooveSeconds, silence());
    giveGrid(first);
    writeLooseEvents(first, {shotAt(1, 8.0, a3t::Origin::prepared)});

    EXPECT_EQ(run({"--replace"}), 0) << out << err;
    EXPECT_FALSE(stemevents::fileFor(first).existsAsFile()) << "D8: deleted, not an empty list";
    EXPECT_NE(out.find("Song: removed Song - 1 - drums.a3events.json (0 hand kept, 0 prepared)"), std::string::npos) << out;
}

TEST_F(Library, ADamagedOrNewerLooseEventsFileIsLeftAloneEvenWithReplace)
{
    const auto damaged = loose("Damaged");
    const auto newer = loose("Newer");
    giveGrid(damaged);
    giveGrid(newer);
    ASSERT_TRUE(stemevents::fileFor(damaged).replaceWithText("{ not json"));
    ASSERT_TRUE(stemevents::fileFor(newer).replaceWithText(R"({"version": 99, "events": []})"));

    EXPECT_EQ(run({"--replace"}), 0) << out << err;
    EXPECT_EQ(bytes(stemevents::fileFor(damaged)), "{ not json");
    EXPECT_EQ(bytes(stemevents::fileFor(newer)), R"({"version": 99, "events": []})");
    EXPECT_NE(out.find("skipped Damaged: damaged events file, left alone"), std::string::npos) << out;
    EXPECT_NE(out.find("skipped Newer: newer events file, left alone"), std::string::npos) << out;
}

TEST_F(Library, ALooseSetWithoutAGridIsSkippedAndNothingIsWritten)
{
    const auto first = loose("Song");
    rigEventsFile(first);
    const auto before = snapshot();

    EXPECT_EQ(run(), 0) << out << err;
    EXPECT_EQ(snapshot(), before);
    EXPECT_NE(out.find("skipped Song: no grid"), std::string::npos) << out;
}

TEST_F(Library, SilentOrShortStemsGiveNothingToPrepareAndNoFile)
{
    const auto silent = loose("Silent", grooveSeconds, silence());
    const auto shortOne = loose("Short", 2.0);
    giveGrid(silent);
    giveGrid(shortOne);
    rigEventsFile(silent);
    rigEventsFile(shortOne);

    EXPECT_EQ(run(), 0) << out << err;
    EXPECT_EQ(bytes(stemevents::fileFor(silent)), R"({"version": 1, "events": []})") << "as the rig made it";
    EXPECT_EQ(bytes(stemevents::fileFor(shortOne)), R"({"version": 1, "events": []})");
    EXPECT_NE(out.find("Silent: nothing to prepare"), std::string::npos) << out;
    EXPECT_NE(out.find("Short: nothing to prepare"), std::string::npos) << out;
}

TEST_F(Library, OnlyTouchesTheNamedSet)
{
    const auto song = loose("Song");
    const auto other = loose("Other");
    giveGrid(song);
    giveGrid(other);
    rigEventsFile(song);
    rigEventsFile(other);

    EXPECT_EQ(run({"--only", "Other"}), 0) << out << err;
    EXPECT_TRUE(looseEvents(song).empty());
    EXPECT_FALSE(looseEvents(other).empty());
}

TEST_F(Library, AnOriginalsFolderIsNotASet)
{
    const auto first = loose("Song", grooveSeconds, groove(), "Artist/originals");
    EXPECT_EQ(run(), 0) << out << err;
    EXPECT_FALSE(stemevents::fileFor(first).existsAsFile());
    EXPECT_EQ(out.find("Song"), std::string::npos) << out;
}

// ---- .a3mkv: into the file itself, unless the rig keeps a sidecar beside it ----

TEST_F(Library, AnA3mkvWithoutASidecarGetsItsEventsInsideTheFileAndNoSidecarAppears)
{
    const auto track = a3mkv("Track");
    const auto revision = a3t::openTrack(track).data.revision;

    EXPECT_EQ(run(), 0) << out << err;
    EXPECT_FALSE(a3t::sidecarFileFor(track).exists()) << "a copied .a3mkv alone carries its events";
    const auto own = ownEvents(track);
    ASSERT_FALSE(own.empty());
    EXPECT_EQ(own, expected(track));
    EXPECT_EQ(a3t::openTrack(track).data.revision, revision + 1);
    EXPECT_TRUE(a3t::verifyTrack(track).ok);
    EXPECT_NE(out.find("Track: wrote Track.a3mkv (0 hand kept, "), std::string::npos) << out;
    EXPECT_TRUE(a3t::readLevels(track).has_value()) << "the measured levels are in the file too";
    EXPECT_TRUE(track.getParentDirectory().findChildFiles(juce::File::findFiles, true, "*.a3analysis.json").isEmpty())
        << "no levels file beside an .a3mkv";
    for (const auto& [path, data] : snapshot())
        EXPECT_FALSE(path.contains("backup") || path.containsIgnoreCase("temp")) << "left behind: " << path;
}

TEST_F(Library, AnA3mkvWithARigSidecarGetsItsEventsInTheSidecarAndTheFileOnlyItsLevels)
{
    const auto track = a3mkv("Track");
    a3t::Sidecar rig;
    rig.basedOnUuid = a3t::openTrack(track).data.uuid;
    rig.basedOnRevision = a3t::openTrack(track).data.revision;
    rig.trackFields.set("rating", 4);
    ASSERT_TRUE(a3t::saveSidecar(a3t::sidecarFileFor(track), rig));
    auto before = a3t::openTrack(track).data;

    EXPECT_EQ(run(), 0) << out << err;
    before.analysis.levels = a3t::AttachmentRef{a3t::levelsAttachment, a3t::levelsVersion, {}};
    EXPECT_EQ(a3t::openTrack(track).data, before)
        << "the rig keeps its changes in the sidecar: the file gains its measured levels, its a3t.json nothing else";
    EXPECT_TRUE(a3t::readLevels(track).has_value());
    EXPECT_TRUE(track.getParentDirectory().findChildFiles(juce::File::findFiles, true, "*.a3analysis.json").isEmpty())
        << "no levels file beside an .a3mkv";
    const auto sidecar = a3t::loadSidecar(a3t::sidecarFileFor(track));
    ASSERT_EQ(sidecar.status, a3t::Status::ok);
    EXPECT_EQ((int)sidecar.sidecar.trackFields["rating"], 4) << "the rig's other changes stay";
    ASSERT_TRUE(sidecar.sidecar.events.has_value());
    EXPECT_EQ(playedEvents(track), expected(track));
    EXPECT_NE(out.find("Track: wrote Track.a3events.json (0 hand kept, "), std::string::npos) << out;
}

// Open in Tunes or on a deck: the window's own save refuses a file with a sidecar that appeared, so nothing it shows is
// written over; the file stays as it is.
TEST_F(Library, AnA3mkvInUseIsLeftForLaterAndNoSidecarIsMade)
{
    const auto track = a3mkv("Track");
    juce::MemoryBlock before;
    track.loadFileAsData(before);

    const auto result = eventsbatch::prepareA3mkvFile(track, {}, formats, {}, false, true);
    EXPECT_EQ(result.outcome, eventsbatch::Outcome::inUse) << result.line;
    EXPECT_EQ(eventsbatch::groupOf(result.outcome), eventsbatch::Group::skipped);
    EXPECT_TRUE(result.line.contains("open on a deck, left for later")) << result.line;
    juce::MemoryBlock after;
    track.loadFileAsData(after);
    EXPECT_EQ(after, before);
    EXPECT_EQ(namesBeside(track), juce::StringArray("Track.a3mkv")) << "no sidecar made in the library";
}

// In use with the rig's sidecar beside it: that sidecar is written, as before.
TEST_F(Library, AnA3mkvInUseWithARigSidecarGetsItsEventsInThatSidecar)
{
    const auto track = a3mkv("Track");
    a3t::Sidecar rig;
    rig.basedOnUuid = a3t::openTrack(track).data.uuid;
    rig.basedOnRevision = a3t::openTrack(track).data.revision;
    rig.trackFields.set("rating", 4);
    ASSERT_TRUE(a3t::saveSidecar(a3t::sidecarFileFor(track), rig));
    juce::MemoryBlock before;
    track.loadFileAsData(before);

    const auto result = eventsbatch::prepareA3mkvFile(track, {}, formats, {}, false, true);
    EXPECT_EQ(result.outcome, eventsbatch::Outcome::wrote) << result.line;
    juce::MemoryBlock after;
    track.loadFileAsData(after);
    EXPECT_EQ(after, before);
    EXPECT_EQ(playedEvents(track), expected(track));
    EXPECT_EQ(namesBeside(track), juce::StringArray("Track.a3events.json", "Track.a3mkv"));
}

// Open on a deck, its sidecar is the only target: no whole-file rewrite under an open set, not even for the levels.
TEST_F(Library, AnA3mkvInUseGetsNoLevelsInTheFile)
{
    const auto track = a3mkv("Track");

    const auto result = eventsbatch::prepareA3mkvFile(track, {}, formats, {}, false, true);
    EXPECT_EQ(result.outcome, eventsbatch::Outcome::inUse) << result.line;
    EXPECT_FALSE(a3t::readLevels(track).has_value());
    EXPECT_FALSE(result.line.contains("levels")) << result.line;
    EXPECT_TRUE(track.getParentDirectory().findChildFiles(juce::File::findFiles, true, "*.a3analysis.json").isEmpty())
        << "nor beside it";
}

// `a3tunes events` on a library as it comes: one .a3mkv, no sidecar, no json beside it. Afterwards the set alone holds
// its events and levels, and nothing lies beside it: the writers' lock is in the cache (a3t::lockPathFor).
TEST_F(Library, AnA3mkvAloneEndsAloneWithItsEventsAndLevelsInside)
{
    const auto track = a3mkv("Track");
    const auto folder = track.getParentDirectory();
    ASSERT_EQ(folder.findChildFiles(juce::File::findFiles, true).size(), 1);

    EXPECT_EQ(run(), 0) << out << err;
    EXPECT_EQ(ownEvents(track), expected(track));
    EXPECT_TRUE(a3t::readLevels(track).has_value());
    EXPECT_TRUE(a3t::verifyTrack(track).ok);
    juce::StringArray names;
    for (const auto& f : folder.findChildFiles(juce::File::findFiles, true))
        names.add(f.getRelativePathFrom(folder));
    names.sort(false);
    EXPECT_EQ(names, juce::StringArray({"Track.a3mkv"}))
        << "no lock, no .a3events.json, no .a3analysis.json, no way back left: " << names.joinIntoString(", ");
    EXPECT_TRUE(a3t::lockPathFor(track).existsAsFile()) << "the lock was taken, outside the library";
}

// Events into the file: the levels measured for them went in the same rewrite, so nothing is left for a second one.
TEST_F(Library, AnA3mkvWhoseEventsGoIntoTheFileGetsItsLevelsInTheSameRewrite)
{
    const auto track = a3mkv("Track");
    const auto set = a3mkvStemSet(track, readA3mkvInfo(track));
    levelsinfile::Deferred levels(set);
    prepareevents::Options options;
    options.storeA3mkvLevels = levels.writer();

    const auto result = eventsbatch::prepareA3mkvSet(set, BeatGrid{grooveBpm, grooveFirstBeat}, options, formats, {},
                                                     false, false, &levels);
    ASSERT_EQ(result.outcome, eventsbatch::Outcome::wrote) << result.line;
    EXPECT_FALSE(levels.holdsLevels()) << "stored with the events: nothing left for a second rewrite";
    EXPECT_TRUE(a3t::readLevels(track).has_value());
    EXPECT_EQ(ownEvents(track), expected(track));
}

TEST_F(Library, ALockedA3mkvIsAWriteFailureAndNothingIsWritten)
{
    const auto track = a3mkv("Track");
    FileLock other(a3t::lockPathFor(track));
    ASSERT_EQ(other.tryAcquire(), FileLock::Result::acquired);
    juce::MemoryBlock before;
    track.loadFileAsData(before);

    EXPECT_EQ(run(), 2) << out << err;
    juce::MemoryBlock after;
    track.loadFileAsData(after);
    EXPECT_EQ(after, before) << "the file as it was";
    EXPECT_FALSE(a3t::sidecarFileFor(track).exists()) << "and no sidecar instead";
    for (const auto& [path, data] : snapshot())
        EXPECT_FALSE(path.contains("backup") || path.containsIgnoreCase("temp")) << "left behind: " << path;
    EXPECT_NE(out.find("skipped Track: "), std::string::npos) << out;
    EXPECT_NE(out.find("being written"), std::string::npos) << out;
    EXPECT_NE(out.find("failed 1 (1 write failed)"), std::string::npos) << out;
}

TEST_F(Library, ASecondRunOnAWrittenA3mkvKeepsOrFindsItUnchangedAndWritesNothing)
{
    a3mkv("Track");
    EXPECT_EQ(run(), 0) << out << err;
    const auto once = snapshot();

    EXPECT_EQ(run(), 0) << out << err;
    EXPECT_NE(out.find("kept: Track already has events"), std::string::npos) << out;
    EXPECT_EQ(snapshot(), once);
    EXPECT_EQ(run({"--replace"}), 0) << out << err;
    EXPECT_NE(out.find("Track: unchanged ("), std::string::npos) << out;
    EXPECT_EQ(snapshot(), once) << "no new file, no rewrite (the levels are in the file, keyed by its audio)";
}

TEST_F(Library, AnA3mkvWithEventsIsKeptWithoutReplaceAndGetsNoSidecar)
{
    const auto track = a3mkv("Track", {shotAt(1, 8.0, a3t::Origin::prepared)});
    EXPECT_EQ(run(), 0) << out << err;
    EXPECT_FALSE(a3t::sidecarFileFor(track).exists());
    EXPECT_NE(out.find("kept: Track already has events; use --replace to redo the prepared ones"), std::string::npos)
        << out;
}

TEST_F(Library, ReplaceOnAnA3mkvKeepsHandShotsAndPositionsAndRedoesThePreparedShots)
{
    const auto hand = shotAt(2, 9.0, a3t::Origin::hand);
    const auto position = positionAt(1, 4.0);
    const auto stale = shotAt(3, 30.0, a3t::Origin::prepared);
    const auto track = a3mkv("Track", {hand, position, stale});

    EXPECT_EQ(run({"--replace"}), 0) << out << err;
    auto want = expected(track, eventrules::RuleSet::v3, {{2, 9.0}});
    want.push_back(hand);
    want.push_back(position);
    EXPECT_EQ(playedEvents(track), sorted(want));
    for (const auto& e : playedEvents(track))
        if (e.origin == a3t::Origin::prepared && e.stem == 2)
            EXPECT_GE(std::abs(e.beat - 9.0), eventrules::minGapBeats) << "no prepared shot beside the hand one";
}

// A thumbs-up says "this one is good": the rules' own shot that carries it is kept like a hand shot, and its slot
// keeps the new prepared shots away, as a hand shot's does. An unrated prepared shot is still redone.
TEST_F(Library, ReplaceOnAnA3mkvKeepsAPreparedShotWithAThumbsUp)
{
    auto liked = shotAt(3, 30.0, a3t::Origin::prepared);
    liked.good = true;
    const auto unrated = shotAt(1, 8.0, a3t::Origin::prepared);
    const auto track = a3mkv("Track", {liked, unrated});

    EXPECT_EQ(run({"--replace"}), 0) << out << err;
    auto want = expected(track, eventrules::RuleSet::v3, {{3, 30.0}});
    want.push_back(liked);
    EXPECT_EQ(playedEvents(track), sorted(want));
    const auto played = playedEvents(track);
    EXPECT_NE(std::find(played.begin(), played.end(), liked), played.end()) << "the liked shot, with its mark";
    EXPECT_EQ(std::find(played.begin(), played.end(), unrated), played.end()) << "the unrated one was redone";
}

// Rules v5 round 2 places voices and drums with positions: a replace redoes the prepared ones and keeps the hand ones.
TEST_F(Library, ReplaceOnAnA3mkvRedoesThePreparedPositionsAndKeepsTheHandOnes)
{
    const auto hand = positionAt(1, 4.0);
    auto stalePosition = positionAt(3, 20.0);
    stalePosition.origin = a3t::Origin::prepared;
    a3t::Event staleReset;
    staleReset.type = a3t::EventType::resetpos;
    staleReset.stem = 3;
    staleReset.beat = 28.0;
    staleReset.origin = a3t::Origin::prepared;
    const auto track = a3mkv("Track", {hand, stalePosition, staleReset});

    EXPECT_EQ(run({"--replace"}), 0) << out << err;
    auto want = expected(track, eventrules::RuleSet::v3);
    want.push_back(hand);
    EXPECT_EQ(playedEvents(track), sorted(want));
}

TEST_F(Library, ReplaceOnAnA3mkvReadsTheSidecarsEventsAndKeepsItsOtherSections)
{
    const auto track = a3mkv("Track");
    a3t::Sidecar sidecar;
    sidecar.basedOnUuid = a3t::openTrack(track).data.uuid;
    sidecar.basedOnRevision = a3t::openTrack(track).data.revision;
    const auto hand = shotAt(0, 12.0, a3t::Origin::hand);
    sidecar.events = std::vector<a3t::Event>{hand, shotAt(3, 20.0, a3t::Origin::prepared)};
    sidecar.trackFields.set("rating", 4);
    ASSERT_TRUE(a3t::saveSidecar(a3t::sidecarFileFor(track), sidecar));

    EXPECT_EQ(run({"--replace"}), 0) << out << err;
    const auto loaded = a3t::loadSidecar(a3t::sidecarFileFor(track));
    ASSERT_EQ(loaded.status, a3t::Status::ok);
    EXPECT_EQ((int)loaded.sidecar.trackFields["rating"], 4) << "the rig's other changes stay";
    auto want = expected(track, eventrules::RuleSet::v3, {{0, 12.0}});
    want.push_back(hand);
    EXPECT_EQ(playedEvents(track), sorted(want));
}

TEST_F(Library, AReplaceThatLeavesNothingClearsTheA3mkvsOwnPreparedShotsInTheFile)
{
    const auto track = a3mkv("Track", {shotAt(1, 8.0, a3t::Origin::prepared)}, true, grooveSeconds, silence());

    EXPECT_EQ(run({"--replace"}), 0) << out << err;
    EXPECT_TRUE(ownEvents(track).empty()) << "the file's stale prepared shot is gone from the file";
    EXPECT_FALSE(a3t::sidecarFileFor(track).exists());
}

TEST_F(Library, AReplaceThatLeavesNothingDeletesASidecarThatHeldOnlyThat)
{
    const auto track = a3mkv("Track", {}, true, grooveSeconds, silence());
    a3t::Sidecar sidecar;
    sidecar.basedOnUuid = a3t::openTrack(track).data.uuid;
    sidecar.events = std::vector<a3t::Event>{shotAt(1, 8.0, a3t::Origin::prepared)};
    ASSERT_TRUE(a3t::saveSidecar(a3t::sidecarFileFor(track), sidecar));

    EXPECT_EQ(run({"--replace"}), 0) << out << err;
    EXPECT_FALSE(a3t::sidecarFileFor(track).exists()) << "D8: nothing left to say, so no sidecar";
    EXPECT_NE(out.find("Track: removed Track.a3events.json (0 hand kept, 0 prepared)"), std::string::npos) << out;
}

TEST_F(Library, ADamagedNewerOrForeignSidecarIsLeftAloneEvenWithReplace)
{
    const auto damaged = a3mkv("Damaged");
    const auto newer = a3mkv("Newer");
    const auto foreign = a3mkv("Foreign");
    const auto v1 = a3mkv("Vone");
    ASSERT_TRUE(a3t::sidecarFileFor(damaged).replaceWithText("{ not json"));
    ASSERT_TRUE(a3t::sidecarFileFor(newer).replaceWithText(R"({"version": 99, "based_on": {"uuid": "x", "revision": 1}})"));
    a3t::Sidecar other;
    other.basedOnUuid = a3t::newUuid();
    other.trackFields.set("rating", 2);
    ASSERT_TRUE(a3t::saveSidecar(a3t::sidecarFileFor(foreign), other));
    writeLooseEvents(v1.getSiblingFile("Vone.flac"), {shotAt(1, 8.0, a3t::Origin::hand)}); // Vone.a3events.json, v1
    const auto before = snapshot();

    EXPECT_EQ(run({"--replace"}), 0) << out << err;
    EXPECT_EQ(snapshot(), before);
    EXPECT_NE(out.find("skipped Damaged: damaged sidecar, left alone (Damaged.a3events.json)"), std::string::npos) << out;
    EXPECT_NE(out.find("skipped Newer: newer sidecar, left alone (Newer.a3events.json)"), std::string::npos) << out;
    EXPECT_NE(out.find("skipped Foreign: sidecar of another track, left alone (Foreign.a3events.json)"), std::string::npos)
        << out;
    EXPECT_NE(out.find("skipped Vone: a v1 events file has the sidecar's name, left alone (Vone.a3events.json)"),
              std::string::npos)
        << out;
}

TEST_F(Library, AnA3mkvWithoutAGridIsSkipped)
{
    a3mkv("Track", {}, false);
    a3mkv("WithEvents", {shotAt(1, 8.0, a3t::Origin::hand)}, false);
    const auto before = snapshot();
    EXPECT_EQ(run(), 0) << out << err;
    EXPECT_EQ(snapshot(), before);
    EXPECT_NE(out.find("skipped Track: no grid (none in the .a3mkv or its sidecar)"), std::string::npos) << out;
    EXPECT_NE(out.find("skipped WithEvents: no grid (none in the .a3mkv or its sidecar)"), std::string::npos)
        << "the grid is asked before the events, as the Python asks: " << out;
}

TEST_F(Library, ASilentA3mkvWithoutEventsHasNothingToPrepareAndGetsNoSidecar)
{
    const auto track = a3mkv("Track", {}, true, grooveSeconds, silence());
    EXPECT_EQ(run(), 0) << out << err;
    EXPECT_FALSE(a3t::sidecarFileFor(track).exists());
    EXPECT_NE(out.find("Track: nothing to prepare"), std::string::npos) << out;
}

TEST_F(Library, AnA3mkvsSeedsAreNamedAfterItsFileNotItsTitle)
{
    const auto track = a3mkv("Track", {}, true, grooveSeconds, groove(), "Artist/Album", "Another Title");
    EXPECT_EQ(run(), 0) << out << err;
    const auto played = playedEvents(track);
    ASSERT_FALSE(played.empty());
    EXPECT_EQ(played, expected(track)) << "seedNameFor(file): \"Track\", as a loose set's seeds follow its file";
}

TEST_F(Library, AHandShotOnTheRulesOwnSlotOfAnA3mkvKeepsThePreparedOnesAway)
{
    // where the rules would put their first shot, the DJ has put his own
    const auto probe = a3mkv("Probe");
    const auto fresh = expected(probe);
    ASSERT_FALSE(fresh.empty());
    probe.deleteFile();
    auto hand = fresh.front();
    hand.origin = a3t::Origin::hand;
    hand.shape = a3t::Shape::scat;
    const auto track = a3mkv("Track", {hand});

    EXPECT_EQ(run({"--replace"}), 0) << out << err;
    for (const auto& e : playedEvents(track))
        if (e.origin == a3t::Origin::prepared && e.stem == hand.stem)
            EXPECT_GE(std::abs(e.beat - hand.beat), eventrules::minGapBeats) << "beat " << e.beat;
    EXPECT_EQ(playedEvents(track), sorted([&] {
                  auto want = expected(track, eventrules::RuleSet::v3, {{hand.stem, hand.beat}});
                  want.push_back(hand);
                  return want;
              }()));
}

TEST_F(Library, AnInterruptAfterTheRulesWritesNoSidecar)
{
    const auto track = a3mkv("Track");
    const auto set = setOf(track);
    bool rulesDone = false;
    prepareevents::Progress progress;
    progress.onStage = [&](prepareevents::Stage stage) { rulesDone = rulesDone || stage == prepareevents::Stage::rules; };
    progress.shouldAbort = [&] { return rulesDone; };
    BeatGrid grid;
    grid.bpm = grooveBpm;
    grid.firstBeat = grooveFirstBeat;

    const auto result = eventsbatch::prepareA3mkvSet(set, grid, {}, formats, progress);
    EXPECT_EQ(result.outcome, eventsbatch::Outcome::interrupted) << result.line;
    EXPECT_FALSE(a3t::sidecarFileFor(track).exists());
}

TEST_F(Library, ADamagedA3mkvIsLeftAlone)
{
    const auto track = a3mkv("Track");
    // a3t.json unreadable: the audio still plays, the metadata is gone (a3t::Status::damaged)
    const auto bare = temp.dir.getChildFile("bare.a3mkv");
    ASSERT_TRUE(testaudio::runTool({"ffmpeg", "-v", "error", "-y", "-i", track.getFullPathName(), "-map", "0:a",
                                    "-c", "copy", "-f", "matroska", bare.getFullPathName()}))
        << "needs ffmpeg";
    ASSERT_TRUE(bare.moveFileTo(track));
    ASSERT_EQ(a3t::openTrack(track).status, a3t::Status::damaged);
    const auto before = snapshot();

    EXPECT_EQ(run({"--replace"}), 0) << out << err;
    EXPECT_EQ(snapshot(), before);
    EXPECT_NE(out.find("skipped Track: damaged .a3mkv, left alone"), std::string::npos) << out;
}

// ---- the whole run ----

TEST_F(Library, ADryRunWritesNothingAtAllAndSaysWhatItWouldWrite)
{
    const auto first = loose("Song");
    giveGrid(first);
    rigEventsFile(first);
    const auto track = a3mkv("Track");
    const auto replaced = a3mkv("Replaced", {shotAt(1, 8.0, a3t::Origin::prepared)});
    const auto before = snapshot();

    EXPECT_EQ(run({"--dry-run", "--replace"}), 0) << out << err;
    EXPECT_EQ(snapshot(), before) << "no events, no sidecar, no levels file";
    EXPECT_NE(out.find("Song: would write Song - 1 - drums.a3events.json"), std::string::npos) << out;
    EXPECT_NE(out.find("Track: would write Track.a3mkv"), std::string::npos) << out;
    EXPECT_NE(out.find("Replaced: would write Replaced.a3mkv"), std::string::npos) << out;
}

TEST_F(Library, OneLineASetThenTheSummaryByGroupAndReason)
{
    const auto alpha = loose("Alpha");
    giveGrid(alpha);
    rigEventsFile(alpha);
    rigEventsFile(loose("Beta")); // no grid
    a3mkv("Gamma", {shotAt(1, 8.0, a3t::Origin::prepared)});
    const auto delta = loose("Delta", grooveSeconds, silence());
    giveGrid(delta);
    rigEventsFile(delta);

    EXPECT_EQ(run(), 0) << out << err;
    std::vector<std::string> lines;
    std::istringstream stream(out);
    for (std::string line; std::getline(stream, line);)
        lines.push_back(line);
    ASSERT_EQ(lines.size(), 5u) << out;
    EXPECT_EQ(lines.back(), "done 2 (1 wrote, 1 nothing to prepare), skipped 2 (1 kept, 1 no grid), failed 0");
}

TEST_F(Library, ASetWhoseStemsCannotBeReadFailsTheRunAndTheRestGoesOn)
{
    const auto bad = loose("Bad");
    // the levels need every stem: the last one is no audio now (its length still comes from the first)
    ASSERT_TRUE(bad.getSiblingFile("Bad - 4 - vocals.flac").replaceWithText("not audio"));
    giveGrid(bad);
    rigEventsFile(bad);
    const auto good = loose("Good");
    giveGrid(good);
    rigEventsFile(good);

    EXPECT_EQ(run(), 2) << out << err;
    EXPECT_TRUE(looseEvents(bad).empty());
    EXPECT_FALSE(looseEvents(good).empty()) << "one failure does not stop the run";
    EXPECT_NE(out.find("skipped Bad: "), std::string::npos) << out;
    EXPECT_NE(out.find("failed 1 (1 no analysis)"), std::string::npos) << out;
}

TEST_F(Library, ALibraryThatIsNoFolderIsAnError)
{
    juce::String error;
    auto options = parseEvents(juce::StringArray{temp.dir.getChildFile("nope").getFullPathName()}, error);
    ASSERT_TRUE(options.has_value()) << error;
    std::ostringstream o, e;
    EXPECT_EQ(prepareLibraryEvents(*options, [] { return false; }, o, e), 2);
    EXPECT_NE(e.str().find("not a folder"), std::string::npos) << e.str();
}

TEST_F(Library, OnlyWithoutSuchASetIsAnError)
{
    giveGrid(loose("Song"));
    EXPECT_EQ(run({"--only", "Nope"}), 2) << out << err;
    EXPECT_NE(err.find("no set called Nope"), std::string::npos) << err;
    EXPECT_FALSE(stemevents::fileFor(root().getChildFile("Artist/Album/Song - 1 - drums.flac")).existsAsFile());
}

TEST_F(Library, AnInterruptMidRunLeavesNoPartialFileAndStopsTheRun)
{
    const auto first = loose("Alpha");
    const auto second = loose("Beta");
    const auto third = loose("Gamma");
    for (const auto& f : {first, second, third})
    {
        giveGrid(f);
        rigEventsFile(f);
    }
    // trips while Beta's stems are being measured: Alpha is written whole, Beta not at all
    int askedAfterAlpha = 0;
    const auto cancelled = [&] { return !looseEvents(first).empty() && ++askedAfterAlpha > 3; };

    EXPECT_EQ(run({}, cancelled), 2) << out << err;
    EXPECT_EQ(looseEvents(first), expected(first));
    EXPECT_TRUE(looseEvents(second).empty());
    EXPECT_FALSE(stemlevels::fileFor(second).existsAsFile()) << "no levels file half measured";
    EXPECT_TRUE(looseEvents(third).empty());
    EXPECT_EQ(out.find("Gamma"), std::string::npos) << "the run stops: " << out;
    EXPECT_NE(out.find("Beta: aborted, nothing written"), std::string::npos) << out;
    EXPECT_NE(out.find("interrupted"), std::string::npos) << out;
    for (const auto& [path, data] : snapshot())
        EXPECT_FALSE(path.containsIgnoreCase("temp")) << "a temporary left behind: " << path;
}

TEST_F(Library, AnInterruptJustBeforeASidecarWriteLeavesTheTrackAsItWas)
{
    const auto track = a3mkv("Track", {shotAt(1, 8.0, a3t::Origin::prepared)});
    const auto before = snapshot();
    // the levels are measured before the rules and the write, and stored in the file only after it: trip on the rules
    bool rulesDone = false;
    prepareevents::Progress progress;
    progress.onStage = [&](prepareevents::Stage stage) { rulesDone = rulesDone || stage == prepareevents::Stage::rules; };
    progress.shouldAbort = [&] { return rulesDone; };
    prepareevents::Options options;
    options.replace = true;

    const auto result = eventsbatch::prepareA3mkvFile(track, options, formats, progress);
    EXPECT_EQ(result.outcome, eventsbatch::Outcome::interrupted) << result.line;
    EXPECT_FALSE(a3t::sidecarFileFor(track).exists());
    juce::MemoryBlock bytesNow;
    track.loadFileAsData(bytesNow);
    EXPECT_EQ(bytesNow, before.at(track.getFullPathName())) << "not even the measured levels";
    EXPECT_TRUE(track.getParentDirectory().findChildFiles(juce::File::findFiles, true, "*.a3analysis.json").isEmpty());
    EXPECT_TRUE(result.line.contains("aborted")) << result.line;
}

TEST_F(Library, TwoRunsOnTheSameLibraryWriteTheSameBytes)
{
    const auto first = loose("Song");
    giveGrid(first);
    rigEventsFile(first);
    a3mkv("Track", {shotAt(2, 9.0, a3t::Origin::hand)});

    EXPECT_EQ(run({"--replace"}), 0) << out << err;
    const auto once = snapshot();
    EXPECT_EQ(run({"--replace"}), 0) << out << err;
    EXPECT_EQ(snapshot(), once);
    EXPECT_EQ(countOf(out, ": unchanged ("), 2) << out;

    // and a fresh run from scratch gives the same bytes
    rigEventsFile(first);
    stemlevels::fileFor(first).deleteFile();
    EXPECT_EQ(run({"--replace"}), 0) << out << err;
    EXPECT_EQ(snapshot(), once);
}

TEST_F(Library, ANonPreparedEventCountsAgainstTheCapOfAnA3mkv)
{
    std::vector<a3t::Event> events;
    for (int i = 0; i < a3t::maxEvents - 1; ++i)
        events.push_back(positionAt(i % 4, 0.5 * i));
    const auto track = a3mkv("Track", events);

    EXPECT_EQ(run({"--replace"}), 0) << out << err;
    const auto played = playedEvents(track);
    EXPECT_LE((int)played.size(), a3t::maxEvents);
    EXPECT_EQ((int)played.size(), a3t::maxEvents) << "one room left, one prepared shot";
    EXPECT_TRUE(hasPreparedShot(played));
}

// ---- the program ----

TEST(EventsCommand, TheProgramRunsTheBatchAndReportsItsExitCode)
{
    tiny::TempDir temp;
    const auto library = temp.dir.getChildFile("lib");
    ASSERT_TRUE(library.createDirectory());
    juce::ChildProcess child;
    ASSERT_TRUE(child.start(juce::StringArray{A3TUNES_PATH, "events", library.getFullPathName(), "--cache",
                                              temp.dir.getChildFile("analysis.xml").getFullPathName()}));
    const auto text = child.readAllProcessOutput();
    ASSERT_TRUE(child.waitForProcessToFinish(10000));
    EXPECT_EQ(child.getExitCode(), 0u) << text;
    EXPECT_TRUE(text.contains("done 0, skipped 0, failed 0")) << text;

    juce::ChildProcess missing;
    ASSERT_TRUE(missing.start(juce::StringArray{A3TUNES_PATH, "events", temp.dir.getChildFile("nope").getFullPathName()}));
    const auto refused = missing.readAllProcessOutput();
    ASSERT_TRUE(missing.waitForProcessToFinish(10000));
    EXPECT_EQ(missing.getExitCode(), 2u) << refused;
    EXPECT_TRUE(refused.contains("not a folder")) << refused;
}

// A real SIGINT to the program while it measures the second set: the set in hand is dropped whole,
// the run stops, and the exit code says so.
TEST_F(Library, SigintStopsTheProgramBetweenWholeFiles)
{
    std::vector<juce::File> firsts;
    for (const auto* name : {"A1", "A2", "A3", "A4", "A5", "A6"})
    {
        firsts.push_back(loose(name, 30.0));
        giveGrid(firsts.back());
        rigEventsFile(firsts.back());
    }

    int pipeEnds[2];
    ASSERT_EQ(pipe(pipeEnds), 0);
    const auto pid = fork();
    ASSERT_GE(pid, 0);
    if (pid == 0)
    {
        dup2(pipeEnds[1], STDOUT_FILENO);
        close(pipeEnds[0]);
        const auto library = root().getFullPathName().toStdString();
        const auto cache = cacheFile().getFullPathName().toStdString();
        execl(A3TUNES_PATH, A3TUNES_PATH, "events", library.c_str(), "--cache", cache.c_str(), (char*)nullptr);
        _exit(127);
    }
    close(pipeEnds[1]);

    std::string text;
    char c = 0;
    while (read(pipeEnds[0], &c, 1) == 1)
    {
        text += c;
        if (c == '\n' && text.find("A1: wrote") != std::string::npos)
            break;
    }
    kill(pid, SIGINT);
    while (read(pipeEnds[0], &c, 1) == 1)
        text += c;
    close(pipeEnds[0]);
    int status = 0;
    ASSERT_EQ(waitpid(pid, &status, 0), pid);
    ASSERT_TRUE(WIFEXITED(status)) << "the handler turns SIGINT into a clean stop, not a kill: " << text;
    EXPECT_EQ(WEXITSTATUS(status), 2) << text;
    EXPECT_NE(text.find("A1: wrote"), std::string::npos) << text;
    EXPECT_NE(text.find(": aborted, nothing written"), std::string::npos) << text;
    EXPECT_NE(text.find("not visited"), std::string::npos) << text;

    int written = 0;
    for (const auto& first : firsts)
    {
        const auto file = stemevents::fileFor(first);
        if (stemevents::loadStrict(file).list.events().empty())
            continue;
        ++written;
        EXPECT_EQ(stemevents::loadStrict(file).status, stemevents::Status::ok) << "whole: " << file.getFileName();
    }
    EXPECT_LT(written, 6) << text;
    for (const auto& [path, data] : snapshot())
        EXPECT_FALSE(path.containsIgnoreCase("temp")) << "a temporary left behind: " << path;
}

// ---- rules v5: v4 and the stored analysis -----------------------------------------------------------

namespace
{
analyze::Result buildUpAt(int startBar, int endBar)
{
    analyze::Result r;
    r.analyzer.name = "a3-analyze";
    r.analyzer.version = "1";
    r.bpm = grooveBpm;
    analyze::Event e;
    e.kind = analyze::EventKind::buildUp;
    e.startBar = startBar;
    e.endBar = endBar;
    e.start = grooveFirstBeat + 2.0 * startBar;
    e.end = grooveFirstBeat + 2.0 * endBar;
    e.confidence = 0.9;
    r.events = {e};
    return r;
}
} // namespace

TEST_F(Library, RulesV5WithoutAStoredAnalysisAreV4)
{
    const auto track = a3mkv("Track");
    EXPECT_EQ(run({"--rules", "v5"}), 0) << out << err;
    EXPECT_EQ(playedEvents(track), expected(track, eventrules::RuleSet::v4));
}

TEST_F(Library, RulesV5RiseTheMusicOnAStoredBuildUp)
{
    const auto track = a3mkv("Track");
    ASSERT_EQ(analyzestore::store(track, buildUpAt(2, 4)), "");
    EXPECT_EQ(run({"--rules", "v5"}), 0) << out << err;

    const auto played = playedEvents(track);
    const auto rise = std::find_if(played.begin(), played.end(), [](const a3t::Event& e) {
        return e.stem == 2 && e.beat == 8.0 && e.shape == a3t::Shape::rise && e.origin == a3t::Origin::prepared;
    });
    ASSERT_NE(rise, played.end());
    EXPECT_EQ(rise->bars, 2.0);
    for (const auto& e : played)
        if (e.stem == 2 && &e != &*rise && e.type == a3t::EventType::shot)
            EXPECT_FALSE(e.beat < 16.0 && e.beat + e.bars * 4 > 8.0) << "a v4 shot in the rise's way gives way";
}

TEST(EventsOptions, V5IsV4WithTheAnalysis)
{
    juce::String error;
    const auto options = parseEvents({"/tmp/lib", "--rules", "v5"}, error);
    ASSERT_TRUE(options.has_value()) << error;
    EXPECT_TRUE(options->analysisRules);
    EXPECT_EQ(options->rules, eventrules::RuleSet::v4);
    const auto v4 = parseEvents({"/tmp/lib", "--rules", "v4"}, error);
    ASSERT_TRUE(v4.has_value());
    EXPECT_FALSE(v4->analysisRules);
    EXPECT_FALSE(parseEvents({"/tmp/lib", "--rules", "v6"}, error).has_value());
    EXPECT_TRUE(error.contains("v5")) << error;
}

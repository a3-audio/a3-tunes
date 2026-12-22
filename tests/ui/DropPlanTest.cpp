// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
// A drop of originals, planned before anything runs: folders searched through, the library's sub-folders
// as dropped, sets already made skipped (analysed ones) or only analysed (the rest), one question.
#include "ui/DropPlan.h"
#include "TinyA3mkv.h"

#include <AnalyzeResult.h>
#include <AnalyzeStore.h>

#include <gtest/gtest.h>

#include <map>

namespace
{
struct Drops
{
    tiny::TempDir temp;
    juce::File drops = temp.dir.getChildFile("drops");
    juce::File root = temp.dir.getChildFile("music");

    Drops()
    {
        drops.createDirectory();
        root.createDirectory();
    }

    juce::File file(const juce::String& relative) const
    {
        const auto f = drops.getChildFile(relative);
        f.getParentDirectory().createDirectory();
        f.replaceWithText("audio");
        return f;
    }
};

juce::StringArray describe(const std::vector<DroppedAudio>& found, const juce::File& base)
{
    juce::StringArray lines;
    for (const auto& d : found)
        lines.add(d.file.getRelativePathFrom(base) + " -> [" + d.subfolder + "]");
    return lines;
}

// A library in memory: sets by name, which of them are analysed, and every track's header.
struct FakeLibrary
{
    std::map<juce::String, juce::File> sets;
    std::map<juce::String, bool> analysedSets; // by full path
    juce::StringArray withoutStems;              // full paths of sets that hold the original only
    juce::StringArray unfinished;                // full paths of analysed sets with stems whose 3D events are missing
    std::map<juce::String, AudioHeader> headers; // by file name; missing: 44.1 kHz stereo, 180 s
    juce::StringArray unreadable;

    DropFacts facts()
    {
        DropFacts f;
        f.existingSet = [this](const juce::String& name) -> std::optional<juce::File> {
            const auto found = sets.find(name);
            if (found == sets.end())
                return std::nullopt;
            return found->second;
        };
        f.analysed = [this](const juce::File& set) { return analysedSets[set.getFullPathName()]; };
        f.hasStems = [this](const juce::File& set) { return !withoutStems.contains(set.getFullPathName()); };
        f.unfinished = [this](const juce::File& set) { return unfinished.contains(set.getFullPathName()); };
        f.header = [this](const juce::File& file) -> std::optional<AudioHeader> {
            if (unreadable.contains(file.getFileName()))
                return std::nullopt;
            const auto found = headers.find(file.getFileName());
            return found != headers.end() ? found->second : AudioHeader{44100.0, 2, 180.0};
        };
        return f;
    }
};
} // namespace

TEST(DropPlan, AFolderIsSearchedThroughAndKeepsItsPathBelowTheDroppedFolder)
{
    Drops d;
    d.file("Techno/B.flac");
    d.file("Techno/A.wav");
    d.file("Techno/Deep/C.aiff");
    d.file("Techno/Deep/D.AIF");
    d.file("Techno/notes.txt");
    d.file("Techno/.hidden.wav");
    d.file("Techno/.cache/E.wav");
    const auto found = collectDroppedAudio({d.drops.getChildFile("Techno").getFullPathName()});
    EXPECT_EQ(describe(found, d.drops), juce::StringArray({"Techno/A.wav -> [Techno]", "Techno/B.flac -> [Techno]",
                                                           "Techno/Deep/C.aiff -> [Techno/Deep]",
                                                           "Techno/Deep/D.AIF -> [Techno/Deep]"}))
        << describe(found, d.drops).joinIntoString("\n");
}

TEST(DropPlan, DroppedFilesGoToTheLibraryFolderItselfAndOtherFilesAreLeftOut)
{
    Drops d;
    const auto song = d.file("Song.wav");
    const auto text = d.file("readme.txt");
    const auto found = collectDroppedAudio({song.getFullPathName(), text.getFullPathName(),
                                            d.drops.getChildFile("Empty").getFullPathName()});
    ASSERT_EQ(found.size(), 1u);
    EXPECT_EQ(found[0].file, song);
    EXPECT_EQ(found[0].subfolder, "");
}

TEST(DropPlan, TheTargetIsTheRootPlusTheSubfolder)
{
    const juce::File root("/music");
    EXPECT_EQ(dropTargetFor(root, {juce::File("/x/Techno/Deep/My Track.flac"), "Techno/Deep"}),
              juce::File("/music/Techno/Deep/My Track.a3mkv"));
    EXPECT_EQ(dropTargetFor(root, {juce::File("/x/Song.wav"), ""}), juce::File("/music/Song.a3mkv"));
}

TEST(DropPlan, NewTracksAreSeparatedAndTheirSecondsSummedForTheCost)
{
    FakeLibrary library;
    library.headers["A.wav"] = {44100.0, 2, 60.0};
    library.headers["B.wav"] = {44100.0, 1, 90.0};
    const juce::File root("/music");
    const auto plan = planDrop({{juce::File("/x/Techno/A.wav"), "Techno"}, {juce::File("/x/Techno/B.wav"), "Techno"}},
                               root, library.facts());
    ASSERT_EQ(plan.tracks.size(), 2u);
    EXPECT_EQ(plan.toSeparate, 2);
    EXPECT_EQ(plan.skipped(), 0);
    EXPECT_DOUBLE_EQ(plan.separateSeconds, 150.0);
    EXPECT_EQ(plan.tracks[0].work, DropWork::separate);
    EXPECT_EQ(plan.tracks[0].set, juce::File("/music/Techno/A.a3mkv"));
}

TEST(DropPlan, ASetOfTheSameNameAnywhereInTheLibraryIsNotPaidForTwice)
{
    FakeLibrary library;
    library.sets["Done.a3mkv"] = juce::File("/music/Old/Done.a3mkv");
    library.analysedSets["/music/Old/Done.a3mkv"] = true;
    library.sets["Half.a3mkv"] = juce::File("/music/Techno/Half.a3mkv"); // built, its analysis failed
    const auto plan = planDrop({{juce::File("/x/Techno/Done.wav"), "Techno"},
                                {juce::File("/x/Techno/Half.wav"), "Techno"},
                                {juce::File("/x/Techno/New.wav"), "Techno"}},
                               juce::File("/music"), library.facts());
    ASSERT_EQ(plan.tracks.size(), 3u);
    EXPECT_EQ(plan.tracks[0].work, DropWork::skip);
    EXPECT_EQ(plan.tracks[0].set, juce::File("/music/Old/Done.a3mkv"));
    EXPECT_EQ(plan.tracks[1].work, DropWork::analyseOnly) << "only the missing work is done";
    EXPECT_EQ(plan.tracks[1].set, juce::File("/music/Techno/Half.a3mkv"));
    EXPECT_EQ(plan.tracks[2].work, DropWork::separate);
    EXPECT_EQ(plan.toSeparate, 1);
    EXPECT_EQ(plan.toAnalyse, 1);
    EXPECT_EQ(plan.alreadyDone, 1);
    EXPECT_DOUBLE_EQ(plan.separateSeconds, 180.0) << "only what is separated costs";
}

// A one upload whose stems did not come left the set with the original, grid and hot cues: dropping the
// track again adds its stems, and costs what a separation costs.
TEST(DropPlan, ASetWithoutStemsGetsThemAddedAndCostsTheSeparation)
{
    FakeLibrary library;
    library.sets["Half.a3mkv"] = juce::File("/music/Techno/Half.a3mkv");
    library.analysedSets["/music/Techno/Half.a3mkv"] = true; // stage 1 stored the grid
    library.withoutStems.add("/music/Techno/Half.a3mkv");
    library.headers["Half.wav"] = {44100.0, 2, 200.0};
    const auto plan = planDrop({{juce::File("/x/Techno/Half.wav"), "Techno"}}, juce::File("/music"), library.facts());
    ASSERT_EQ(plan.tracks.size(), 1u);
    EXPECT_EQ(plan.tracks[0].work, DropWork::addStems);
    EXPECT_EQ(plan.tracks[0].set, juce::File("/music/Techno/Half.a3mkv"));
    EXPECT_EQ(plan.toAddStems, 1);
    EXPECT_EQ(plan.alreadyDone, 0);
    EXPECT_DOUBLE_EQ(plan.separateSeconds, 200.0);
    EXPECT_FALSE(plan.nothingToDo());
    const auto question = plan.question(juce::File("/music"), "Cost estimate: about 180 GPU s, no price set");
    EXPECT_TRUE(question.contains("Add the stems to 1 set")) << question;
    EXPECT_TRUE(question.contains("180 GPU s")) << question;
    EXPECT_TRUE(question.contains("one upload")) << question;
}

// A one upload whose stage 2 stopped after the stems went in left an analysed set without its 3D events: dropping the
// track again finishes it (the ANALYZE chain, no separation), it is not skipped as done.
TEST(DropPlan, AnAnalysedSetWithoutItsThreeDEventsIsFinishedNotSkipped)
{
    FakeLibrary library;
    library.sets["Half.a3mkv"] = juce::File("/music/Techno/Half.a3mkv");
    library.analysedSets["/music/Techno/Half.a3mkv"] = true;
    library.unfinished.add("/music/Techno/Half.a3mkv");
    const auto plan = planDrop({{juce::File("/x/Techno/Half.wav"), "Techno"}}, juce::File("/music"), library.facts());
    ASSERT_EQ(plan.tracks.size(), 1u);
    EXPECT_EQ(plan.tracks[0].work, DropWork::analyseOnly);
    EXPECT_EQ(plan.tracks[0].set, juce::File("/music/Techno/Half.a3mkv"));
    EXPECT_EQ(plan.toFinish, 1);
    EXPECT_EQ(plan.toAnalyse, 0);
    EXPECT_EQ(plan.alreadyDone, 0);
    EXPECT_EQ(plan.queued(), 1);
    EXPECT_DOUBLE_EQ(plan.separateSeconds, 0.0) << "nothing is separated";
    EXPECT_FALSE(plan.nothingToDo());
    const auto question = plan.question(juce::File("/music"), "Cost estimate: none");
    EXPECT_TRUE(question.contains("Finish 1 set already in the library without its 3D events")) << question;
}

TEST(DropPlan, ASetWithoutStemsWhoseOriginalTheSeparatorRefusesIsSkipped)
{
    FakeLibrary library;
    library.sets["Half.a3mkv"] = juce::File("/music/Half.a3mkv");
    library.withoutStems.add("/music/Half.a3mkv");
    library.headers["Half.wav"] = {48000.0, 2, 60.0};
    const auto plan = planDrop({{juce::File("/x/Half.wav"), ""}}, juce::File("/music"), library.facts());
    EXPECT_EQ(plan.tracks[0].work, DropWork::skip);
    EXPECT_EQ(plan.notSeparable, 1);
}

TEST(DropPlan, TracksTheSeparatorWouldRefuseAreSkippedWithTheirReason)
{
    FakeLibrary library;
    library.headers["Rate.wav"] = {48000.0, 2, 60.0};
    library.headers["Wide.wav"] = {44100.0, 6, 60.0};
    library.headers["Long.wav"] = {44100.0, 2, 21 * 60.0};
    library.unreadable.add("Broken.wav");
    const auto plan = planDrop({{juce::File("/x/Rate.wav"), ""}, {juce::File("/x/Wide.wav"), ""},
                                {juce::File("/x/Long.wav"), ""}, {juce::File("/x/Broken.wav"), ""}},
                               juce::File("/music"), library.facts());
    EXPECT_EQ(plan.notSeparable, 4);
    EXPECT_TRUE(plan.nothingToDo());
    EXPECT_TRUE(plan.tracks[0].why.contains("44.1 kHz")) << plan.tracks[0].why;
    EXPECT_TRUE(plan.tracks[1].why.contains("channels")) << plan.tracks[1].why;
    EXPECT_TRUE(plan.tracks[2].why.contains("20 min")) << plan.tracks[2].why;
    EXPECT_TRUE(plan.tracks[3].why.isNotEmpty());
}

TEST(DropPlan, TwoDroppedTracksOfOneNameMakeOneSet)
{
    FakeLibrary library;
    const auto plan = planDrop({{juce::File("/x/A/Song.wav"), "A"}, {juce::File("/x/B/Song.flac"), "B"}},
                               juce::File("/music"), library.facts());
    EXPECT_EQ(plan.toSeparate, 1);
    EXPECT_EQ(plan.tracks[1].work, DropWork::skip);
    EXPECT_TRUE(plan.tracks[1].why.contains("same name")) << plan.tracks[1].why;
}

TEST(DropPlan, TheOneQuestionSaysWhatRunsWhatIsSkippedAndTheCost)
{
    FakeLibrary library;
    library.sets["Done.a3mkv"] = juce::File("/music/Done.a3mkv");
    library.analysedSets["/music/Done.a3mkv"] = true;
    library.sets["Half.a3mkv"] = juce::File("/music/Half.a3mkv");
    const auto plan = planDrop({{juce::File("/x/A.wav"), ""}, {juce::File("/x/B.wav"), ""},
                                {juce::File("/x/Done.wav"), ""}, {juce::File("/x/Half.wav"), ""}},
                               juce::File("/music"), library.facts());
    const auto question = plan.question(juce::File("/music"), "Cost estimate: about 108 GPU s, no price set");
    EXPECT_TRUE(question.contains("2 tracks")) << question;
    EXPECT_TRUE(question.contains("1 set")) << "analysed only: " << question;
    EXPECT_TRUE(question.contains("1 skipped")) << question;
    EXPECT_TRUE(question.contains("108 GPU s")) << question;
    EXPECT_TRUE(question.contains("/music")) << question;
    EXPECT_FALSE(plan.nothingToDo());
}

TEST(DropPlan, NothingLeftToDoIsSaidWithoutAQuestion)
{
    FakeLibrary library;
    library.sets["Done.a3mkv"] = juce::File("/music/Done.a3mkv");
    library.analysedSets["/music/Done.a3mkv"] = true;
    const auto plan = planDrop({{juce::File("/x/Done.wav"), ""}}, juce::File("/music"), library.facts());
    EXPECT_TRUE(plan.nothingToDo());
    EXPECT_TRUE(plan.nothingText().contains("1 already in the library")) << plan.nothingText();
}

TEST(DropPlan, TheLibrarysFactsFindSetsBelowEveryRootAndTheirAnalysis)
{
    Drops d;
    const auto made = tiny::write(d.root.getChildFile("Techno"), "Found", tiny::Spec{});
    const auto facts = libraryFacts({d.root});
    const auto found = facts.existingSet("Found.a3mkv");
    ASSERT_TRUE(found.has_value());
    EXPECT_EQ(*found, made);
    EXPECT_FALSE(facts.existingSet("Missing.a3mkv").has_value());
    EXPECT_FALSE(facts.analysed(made)) << "a set without the server's analysis";
    EXPECT_TRUE(facts.hasStems(made)) << "tiny::write makes a set with stems";
    EXPECT_FALSE(facts.unfinished(made)) << "a set without an analysis is ANALYZE's, not unfinished";
    EXPECT_FALSE(facts.header(d.file("not-audio.wav")).has_value());
}

TEST(DropPlan, TheLibrarysFactsCallAnAnalysedSetWithStemsButWithoutEventsUnfinished)
{
    Drops d;
    const auto store = [](const juce::File& set, bool complete) {
        auto parsed = analyze::parse(juce::String(R"({"schema": 1, "analyzer": {"name": "a3-analyze", "version": "1"},
          "tempo": {"bpm": 120.0, "confidence": 0.9}, "beats": [0.5, 1.0], "downbeats": [0.5], "events": []})"));
        ASSERT_TRUE(std::holds_alternative<analyze::Result>(parsed));
        auto result = std::get<analyze::Result>(parsed);
        result.complete = complete;
        ASSERT_EQ(analyzestore::store(set, result), juce::String());
    };
    const auto noEvents = tiny::write(d.root, "NoEvents", tiny::Spec{});
    store(noEvents, true);
    tiny::Spec withEvent;
    withEvent.events = {tiny::shot(1, 2.0)};
    const auto finished = tiny::write(d.root, "Finished", withEvent);
    store(finished, true);
    const auto gridOnly = tiny::write(d.root, "GridOnly", withEvent);
    store(gridOnly, false);
    tiny::Spec original;
    original.stems = 0;
    const auto originalOnly = tiny::write(d.root, "OriginalOnly", original);
    store(originalOnly, false);

    const auto facts = libraryFacts({d.root});
    EXPECT_TRUE(facts.unfinished(noEvents)) << "stems and an analysis, no 3D event";
    EXPECT_FALSE(facts.unfinished(finished));
    EXPECT_TRUE(facts.unfinished(gridOnly)) << "stems, and only the prepare job's grid: the final analysis is missing";
    EXPECT_FALSE(facts.unfinished(originalOnly)) << "its stems are missing: that is the drop's addStems";
}

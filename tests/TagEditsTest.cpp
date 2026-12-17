// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
// The tag editor's logic (mockup tunes-tag-editor-2026-12-17): what a rename, merge or delete does to a track's
// myTags and to the vocabulary, the merge targets, the library's suggestions.
#include "ui/TagEdits.h"

#include <gtest/gtest.h>

using tagedit::Change;
using tags::Vocabulary;

namespace
{
juce::StringArray list(std::initializer_list<const char*> items)
{
    juce::StringArray out;
    for (const auto* item : items)
        out.add(item);
    return out;
}

Vocabulary small()
{
    return Vocabulary({{"Genre", list({"Deep House", "Melodic", "Techno"})},
                       {"Components", list({"Vocal", "Pads", "Choir"})},
                       {"Situation", list({"Peak", "Chill"})}});
}
} // namespace

TEST(TagEdits, ARenameFollowsTheTrackInPlace)
{
    const Change rename{Change::Kind::rename, "Vocal", "Vocals"};
    EXPECT_EQ(tagedit::apply(rename, list({"Peak", "vocal", "rolling"})), list({"Peak", "Vocals", "rolling"}));
    EXPECT_EQ(tagedit::apply(rename, list({"Peak"})), list({"Peak"}));
    EXPECT_TRUE(tagedit::affects(rename, list({"VOCAL"})));
    EXPECT_FALSE(tagedit::affects(rename, list({"Peak"})));
}

TEST(TagEdits, AMergeLeavesTheTargetOnce)
{
    const Change merge{Change::Kind::merge, "Choir", "Vocal"};
    EXPECT_EQ(tagedit::apply(merge, list({"Choir", "Peak"})), list({"Vocal", "Peak"}));
    EXPECT_EQ(tagedit::apply(merge, list({"Vocal", "Peak", "choir"})), list({"Vocal", "Peak"}));
    EXPECT_EQ(tagedit::apply(merge, list({"Choir", "vocal"})), list({"Vocal"})) << "one, in the target's spelling";
}

TEST(TagEdits, ADeleteRemovesEveryCase)
{
    const Change remove{Change::Kind::remove, "Peak", {}};
    EXPECT_EQ(tagedit::apply(remove, list({"peak", "Deep House", "PEAK"})), list({"Deep House"}));
}

TEST(TagEdits, TheVocabularyFollowsTheChange)
{
    auto v = small();
    EXPECT_EQ(tagedit::applyTo(v, {Change::Kind::rename, "Vocal", "Vocals"}), "");
    EXPECT_EQ(v.groups()[1].tags, list({"Vocals", "Pads", "Choir"}));
    EXPECT_EQ(tagedit::applyTo(v, {Change::Kind::merge, "Choir", "Vocals"}), "");
    EXPECT_EQ(v.groups()[1].tags, list({"Vocals", "Pads"}));
    EXPECT_EQ(tagedit::applyTo(v, {Change::Kind::remove, "Pads", {}}), "");
    EXPECT_EQ(v.groups()[1].tags, list({"Vocals"}));
    EXPECT_NE(tagedit::applyTo(v, {Change::Kind::merge, "Vocals", "Peak"}), "") << "only within a group";
    EXPECT_NE(tagedit::applyTo(v, {Change::Kind::remove, "nothing", {}}), "");
}

TEST(TagEdits, ARenameToATagOfTheSameGroupIsAMergeToAsk)
{
    const auto v = small();
    auto plan = tagedit::planRename(v, "Choir", " vocal ");
    EXPECT_EQ(plan.kind, tagedit::RenamePlan::Kind::merge);
    EXPECT_EQ(plan.target, "Vocal");
    plan = tagedit::planRename(v, "Choir", "Choirs");
    EXPECT_EQ(plan.kind, tagedit::RenamePlan::Kind::rename);
    EXPECT_EQ(plan.target, "Choirs");
    plan = tagedit::planRename(v, "Choir", "CHOIR");
    EXPECT_EQ(plan.kind, tagedit::RenamePlan::Kind::rename) << "case only";
    plan = tagedit::planRename(v, "Choir", "Choir");
    EXPECT_EQ(plan.kind, tagedit::RenamePlan::Kind::unchanged);
    plan = tagedit::planRename(v, "Choir", "Peak");
    EXPECT_EQ(plan.kind, tagedit::RenamePlan::Kind::refused);
    EXPECT_TRUE(plan.why.contains("Situation"));
    plan = tagedit::planRename(v, "Choir", "a, b");
    EXPECT_EQ(plan.kind, tagedit::RenamePlan::Kind::refused);
    plan = tagedit::planRename(v, "Choir", "  ");
    EXPECT_EQ(plan.kind, tagedit::RenamePlan::Kind::refused);
}

TEST(TagEdits, MergeTargetsAreTheOtherTagsOfTheSameGroup)
{
    EXPECT_EQ(tagedit::mergeTargets(small(), "pads"), list({"Vocal", "Choir"}));
    EXPECT_TRUE(tagedit::mergeTargets(small(), "nothing").isEmpty());
}

TEST(TagEdits, AGroupDeleteIsADeleteOfEachTag)
{
    const auto changes = tagedit::groupRemoval(small(), 2);
    ASSERT_EQ(changes.size(), 2u);
    EXPECT_EQ(changes[0].kind, Change::Kind::remove);
    EXPECT_EQ(changes[0].tag, "Peak");
    EXPECT_EQ(changes[1].tag, "Chill");
    EXPECT_TRUE(tagedit::groupRemoval(small(), 7).empty());
}

TEST(TagEdits, TheLibrarysFreeTagsAreSuggestedByUse)
{
    auto v = small();
    const std::vector<juce::StringArray> lib{list({"vocal chop", "Peak"}), list({"Vocal Chop", "opener"}),
                                             list({"opener", "vocal chop"}), list({"dirty"})};
    auto found = tagedit::librarySuggestions(v, lib);
    ASSERT_EQ(found.size(), 3u);
    EXPECT_EQ(found[0].tag, "vocal chop") << "the first spelling met";
    EXPECT_EQ(found[0].tracks, 3);
    EXPECT_EQ(found[1].tag, "opener");
    EXPECT_EQ(found[1].tracks, 2);
    EXPECT_EQ(found[2].tag, "dirty");
    v.hide("OPENER");
    found = tagedit::librarySuggestions(v, lib);
    ASSERT_EQ(found.size(), 2u) << "a hidden one is not offered";
    EXPECT_EQ(found[1].tag, "dirty");
}

TEST(TagEdits, ATrackChangesOnlyWhenTheChangeTouchesIt)
{
    const std::vector<juce::StringArray> lib{list({"Vocal"}), list({"Peak"}), list({"vocal", "Peak"})};
    EXPECT_EQ(tagedit::affected({Change::Kind::remove, "Vocal", {}}, lib), (std::vector<int>{0, 2}));
}

// ---- The editor's session: each step undoable while the editor is open ----------------------------------------

namespace
{
// A library of files in memory, written the way the window writes them.
struct Disk
{
    std::vector<tagedit::TrackTags> files{{juce::File("/lib/a.a3mkv"), list({"Vocal", "Peak"})},
                                          {juce::File("/lib/b.a3mkv"), list({"Choir"})},
                                          {juce::File("/lib/c.a3mkv"), list({"Chill", "vocal"})},
                                          {juce::File("/lib/locked.a3mkv"), list({"Vocal"})}};

    tagedit::WriteReport write(const std::vector<Change>& changes)
    {
        tagedit::WriteReport report;
        for (auto& f : files)
        {
            auto after = f.myTags;
            for (const auto& change : changes)
                after = tagedit::apply(change, after);
            if (after == f.myTags)
                continue;
            if (f.file.getFileName() == "locked.a3mkv")
            {
                report.refused.add("locked.a3mkv: read-only");
                continue;
            }
            report.before.push_back(f);
            f.myTags = after;
        }
        return report;
    }

    tagedit::WriteReport restore(const std::vector<tagedit::TrackTags>& before)
    {
        for (const auto& b : before)
            for (auto& f : files)
                if (f.file == b.file)
                    f.myTags = b.myTags;
        return {};
    }

    juce::StringArray of(const char* name) const
    {
        for (const auto& f : files)
            if (f.file.getFileName() == name)
                return f.myTags;
        return {};
    }
};

tagedit::EditSession sessionOn(Disk& disk)
{
    return tagedit::EditSession(small(), [&disk](const std::vector<Change>& c) { return disk.write(c); },
                                [&disk](const std::vector<tagedit::TrackTags>& b) { return disk.restore(b); });
}
} // namespace

TEST(TagEdits, ASessionRenamesInTheVocabularyAndOnTheTracks)
{
    Disk disk;
    auto session = sessionOn(disk);
    const auto report = session.change({{Change::Kind::rename, "Vocal", "Vocals"}});
    EXPECT_EQ(session.vocabulary().groups()[1].tags, list({"Vocals", "Pads", "Choir"}));
    EXPECT_EQ(disk.of("a.a3mkv"), list({"Vocals", "Peak"}));
    EXPECT_EQ(disk.of("c.a3mkv"), list({"Chill", "Vocals"}));
    EXPECT_EQ(report.refused, list({"locked.a3mkv: read-only"})) << "said, not hidden";
    EXPECT_EQ(report.before.size(), 2u);
    EXPECT_TRUE(session.canUndo());
}

TEST(TagEdits, UndoPutsBackTheVocabularyAndTheTracks)
{
    Disk disk;
    auto session = sessionOn(disk);
    session.change({{Change::Kind::merge, "Choir", "Vocal"}});
    EXPECT_EQ(disk.of("b.a3mkv"), list({"Vocal"}));
    EXPECT_EQ(session.edit([](tags::Vocabulary& v) { return v.moveGroup(0, 1) ? juce::String() : juce::String("no"); }), "");
    EXPECT_EQ(session.vocabulary().groups()[0].name, "Components");

    ASSERT_TRUE(session.undo());
    EXPECT_EQ(session.vocabulary().groups()[0].name, "Genre");
    EXPECT_EQ(disk.of("b.a3mkv"), list({"Vocal"})) << "only the last step";
    ASSERT_TRUE(session.undo());
    EXPECT_EQ(session.vocabulary().groups()[1].tags, list({"Vocal", "Pads", "Choir"}));
    EXPECT_EQ(disk.of("b.a3mkv"), list({"Choir"}));
    EXPECT_FALSE(session.canUndo());
    EXPECT_FALSE(session.undo());
}

TEST(TagEdits, ARefusedVocabularyStepWritesNoTrackAndIsNoStep)
{
    Disk disk;
    auto session = sessionOn(disk);
    const auto report = session.change({{Change::Kind::merge, "Vocal", "Peak"}});
    EXPECT_NE(report.error, "");
    EXPECT_EQ(disk.of("a.a3mkv"), list({"Vocal", "Peak"}));
    EXPECT_FALSE(session.canUndo());
    EXPECT_NE(session.edit([](tags::Vocabulary& v) { return v.renameGroup(0, "Situation"); }), "");
    EXPECT_FALSE(session.canUndo());
}

TEST(TagEdits, AGroupDeleteTakesItsTagsOffTheTracksAndTheGroupAway)
{
    Disk disk;
    auto session = sessionOn(disk);
    session.removeGroup(2);
    EXPECT_EQ(session.vocabulary().groups().size(), 2u);
    EXPECT_EQ(disk.of("a.a3mkv"), list({"Vocal"}));
    EXPECT_EQ(disk.of("c.a3mkv"), list({"vocal"}));
    session.undo();
    EXPECT_EQ(session.vocabulary().groups().size(), 3u);
    EXPECT_EQ(disk.of("c.a3mkv"), list({"Chill", "vocal"}));
}

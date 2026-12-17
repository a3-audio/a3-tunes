// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
// The TAGS model (mockup tunes-tags-2026-12-17): the vocabulary, a track's tags in myTags, the library's filter and
// the suggestions.
#include "ui/Tags.h"

#include <gtest/gtest.h>

using tags::Filter;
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
                       {"Components", list({"Vocal", "Pads"})},
                       {"Situation", list({"Peak", "Chill"})}});
}

// Five tracks' myTags.
std::vector<juce::StringArray> library()
{
    return {list({"Deep House", "Peak"}),        // 0
            list({"Melodic", "Peak", "Pads"}),   // 1
            list({"Deep House", "Chill"}),       // 2
            list({"Techno", "Peak", "rolling"}), // 3
            list({"rolling"})};                  // 4
}
} // namespace

TEST(Tags, DefaultsAreGenreComponentsSituation)
{
    const auto v = Vocabulary::defaults();
    ASSERT_EQ(v.groups().size(), 3u);
    EXPECT_EQ(v.groups()[0].name, "Genre");
    EXPECT_EQ(v.groups()[1].name, "Components");
    EXPECT_EQ(v.groups()[2].name, "Situation");
    EXPECT_TRUE(v.groups()[0].tags.contains("Deep House"));
    EXPECT_TRUE(v.groups()[1].tags.contains("Bassline"));
    EXPECT_TRUE(v.groups()[2].tags.contains("Peak"));
}

TEST(Tags, GroupOfIgnoresCase)
{
    const auto v = small();
    EXPECT_EQ(v.groupOf("deep house"), 0);
    EXPECT_EQ(v.groupOf("PEAK"), 2);
    EXPECT_EQ(v.groupOf("rolling"), -1);
    EXPECT_EQ(v.spelling("deep house"), "Deep House");
    EXPECT_EQ(v.groupNamed("situation"), 2);
}

TEST(Tags, AddTagRefusesEmptyDuplicateAndComma)
{
    auto v = small();
    EXPECT_EQ(v.addTag(1, "  Bassline "), "");
    EXPECT_TRUE(v.groups()[1].tags.contains("Bassline"));
    EXPECT_NE(v.addTag(1, "  "), "");
    EXPECT_NE(v.addTag(0, "peak"), "") << "a name is unique across groups";
    EXPECT_NE(v.addTag(0, "a, b"), "") << "a comma splits the free text";
    EXPECT_NE(v.addTag(7, "x"), "") << "no such group";
}

TEST(Tags, AddGroupRefusesDuplicateAndTheFreeGroupsName)
{
    auto v = small();
    EXPECT_EQ(v.addGroup("Vibe"), "");
    ASSERT_EQ(v.groups().size(), 4u);
    EXPECT_TRUE(v.groups()[3].tags.isEmpty());
    EXPECT_NE(v.addGroup("genre"), "");
    EXPECT_NE(v.addGroup(tags::freeGroupName), "");
    EXPECT_NE(v.addGroup(""), "");
}

TEST(Tags, JsonRoundTripAndRefusal)
{
    auto v = small();
    v.addGroup("Vibe");
    v.addTag(3, "Dark");
    juce::String error;
    const auto back = Vocabulary::fromJson(juce::JSON::parse(juce::JSON::toString(v.toJson())), error);
    ASSERT_TRUE(back.has_value()) << error;
    ASSERT_EQ(back->groups().size(), 4u);
    EXPECT_EQ(back->groups()[3].name, "Vibe");
    EXPECT_EQ(back->groups()[3].tags, list({"Dark"}));

    EXPECT_FALSE(Vocabulary::fromJson(juce::JSON::parse("{\"version\": 99, \"groups\": []}"), error).has_value());
    EXPECT_FALSE(Vocabulary::fromJson(juce::JSON::parse("[1,2]"), error).has_value());
}

TEST(Tags, FileLoadAndSave)
{
    const auto folder = juce::File::createTempFile("tags-test");
    ASSERT_TRUE(folder.createDirectory());
    const auto file = folder.getChildFile("tags.json");
    juce::String error;
    Vocabulary v;
    ASSERT_TRUE(v.load(file, error)) << "a missing file is the defaults";
    EXPECT_EQ(v.groups().size(), 3u);
    EXPECT_EQ(v.addTag(0, "Garage"), "");
    ASSERT_TRUE(v.save(file, error)) << error;
    Vocabulary again;
    ASSERT_TRUE(again.load(file, error)) << error;
    EXPECT_TRUE(again.groups()[0].tags.contains("Garage"));

    file.replaceWithText("not json");
    Vocabulary broken;
    EXPECT_FALSE(broken.load(file, error));
    EXPECT_EQ(broken.groups().size(), 3u) << "the defaults stay";
    folder.deleteRecursively();
}

TEST(Tags, ToggledAddsTheVocabularysSpellingAndRemovesEveryCase)
{
    const auto v = small();
    auto mine = list({"rolling"});
    mine = tags::toggled(mine, v, "deep house");
    EXPECT_EQ(mine, list({"rolling", "Deep House"}));
    mine.add("DEEP HOUSE");
    mine = tags::toggled(mine, v, "Deep House");
    EXPECT_EQ(mine, list({"rolling"}));
    EXPECT_TRUE(tags::hasTag(list({"peak"}), "Peak"));
}

TEST(Tags, FreeTextKeepsTheVocabularysTags)
{
    const auto v = small();
    const auto mine = list({"Deep House", "rolling", "Peak", "sunrise-set"});
    EXPECT_EQ(tags::freeTags(mine, v), list({"rolling", "sunrise-set"}));
    EXPECT_EQ(tags::withFreeText(mine, v, " warm , late,,"), list({"Deep House", "Peak", "warm", "late"}));
    EXPECT_EQ(tags::setTags(mine, v), list({"Deep House", "Peak"})) << "in the vocabulary's order";
    EXPECT_EQ(tags::withoutVocabularyTags(mine, v), list({"rolling", "sunrise-set"}));
}

TEST(Tags, FilterGroupsAddMyTagsFromTheLibrary)
{
    const auto groups = tags::filterGroups(small(), library());
    ASSERT_EQ(groups.size(), 4u);
    EXPECT_EQ(groups[3].name, tags::freeGroupName);
    EXPECT_EQ(groups[3].tags, list({"rolling"}));
    EXPECT_EQ(tags::filterGroups(small(), {list({"Peak"})}).size(), 3u) << "no free tags: no such group";
}

TEST(Tags, FilterIsAnyOfWithinAndAllOfBetweenGroups)
{
    const auto groups = tags::filterGroups(small(), library());
    const auto lib = library();
    Filter f;
    EXPECT_FALSE(f.active());
    EXPECT_TRUE(f.matches(lib[4], groups));
    f.toggle("Deep House");
    f.toggle("Melodic");
    EXPECT_TRUE(f.matches(lib[0], groups));
    EXPECT_TRUE(f.matches(lib[1], groups));
    EXPECT_TRUE(f.matches(lib[2], groups));
    EXPECT_FALSE(f.matches(lib[3], groups));
    f.toggle("peak");
    EXPECT_TRUE(f.isOn("Peak"));
    EXPECT_TRUE(f.matches(lib[0], groups));
    EXPECT_TRUE(f.matches(lib[1], groups));
    EXPECT_FALSE(f.matches(lib[2], groups)) << "Chill, not Peak";
    EXPECT_EQ(f.count(lib, groups), 2);
    EXPECT_EQ(f.describe(groups), "Deep House or Melodic and Peak");
    f.clear();
    EXPECT_FALSE(f.active());
    EXPECT_EQ(f.count(lib, groups), 5);
}

TEST(Tags, DescribeUsesTheGroupsSpellingAndOrder)
{
    const auto groups = tags::filterGroups(small(), library());
    Filter f;
    f.toggle("PEAK");
    f.toggle("melodic");
    EXPECT_EQ(f.describe(groups), "Melodic and Peak");
}

TEST(Tags, ChipCountsAreTheRowsAfterATap)
{
    const auto groups = tags::filterGroups(small(), library());
    const auto lib = library();
    Filter f;
    f.toggle("Peak");
    EXPECT_EQ(f.count(lib, groups), 3);
    EXPECT_EQ(f.countIfToggled("Deep House", lib, groups), 1) << "Deep House and Peak";
    EXPECT_EQ(f.countIfToggled("Chill", lib, groups), 4) << "Peak or Chill";
    EXPECT_EQ(f.countIfToggled("Vocal", lib, groups), 0);
    EXPECT_EQ(f.countIfToggled("Peak", lib, groups), 5) << "an on chip: what is left when it goes off";
    EXPECT_EQ(f.countIfToggled("rolling", lib, groups), 1);
}

TEST(Tags, ToggleTwiceInAnyCaseIsOff)
{
    Filter f;
    f.toggle("Peak");
    f.toggle("PEAK");
    EXPECT_FALSE(f.active());
}

// Suggestions: the genre field's styles (`a3tunes enrich` writes Discogs's there), never set by themselves.
TEST(Tags, GenreStylesAreSuggestedInTheGenreGroup)
{
    a3t::TrackInfo track;
    track.genre = "Deep House, Garage , Melodic";
    track.myTags = list({"Melodic"});
    const auto found = tags::suggestionsFor(track, small(), {tags::genreStyles});
    ASSERT_EQ(found.size(), 2u) << "Melodic is set already";
    EXPECT_EQ(found[0].tag, "Deep House");
    EXPECT_EQ(found[0].group, 0);
    EXPECT_EQ(found[1].tag, "Garage");
    EXPECT_EQ(found[1].group, 0) << "not yet a tag: offered in Genre";
    EXPECT_EQ(found[0].source, "Discogs style");
}

TEST(Tags, AStyleThatIsATagElsewhereIsSuggestedThere)
{
    a3t::TrackInfo track;
    track.genre = "peak";
    const auto found = tags::suggestionsFor(track, small(), {tags::genreStyles});
    ASSERT_EQ(found.size(), 1u);
    EXPECT_EQ(found[0].tag, "Peak") << "the vocabulary's spelling";
    EXPECT_EQ(found[0].group, 2);
}

TEST(Tags, SourcesAreCombinedWithoutDuplicates)
{
    a3t::TrackInfo track;
    track.genre = "Techno";
    const tags::SuggestionSource other = [](const a3t::TrackInfo&) {
        return std::vector<tags::Suggestion>{{"techno", -1, "Other"}, {"Vocal", -1, "Other"}};
    };
    const auto found = tags::suggestionsFor(track, small(), {tags::genreStyles, other});
    ASSERT_EQ(found.size(), 2u);
    EXPECT_EQ(found[0].tag, "Techno");
    EXPECT_EQ(found[1].tag, "Vocal");
    EXPECT_EQ(found[1].group, 1);
}

TEST(Tags, TakingASuggestionAddsItToTheVocabularyAndTheTrack)
{
    auto v = small();
    auto mine = list({});
    ASSERT_EQ(tags::take({"Garage", 0, "Discogs style"}, v, mine), "");
    EXPECT_EQ(v.groupOf("Garage"), 0);
    EXPECT_EQ(mine, list({"Garage"}));
}

// ---- The tag editor's vocabulary (mockup tunes-tag-editor-2026-12-17) -------------------------------------------

TEST(Tags, GroupsKeepAColourAndAnOrderThroughJson)
{
    auto v = small();
    EXPECT_EQ(v.colourOf(1), 1) << "without a colour of its own: its position, as before";
    v.setColour(1, 4);
    v.setColour(2, tags::noColour);
    v.setOrder(0, tags::Order::az);
    v.hide("rolling");
    juce::String error;
    const auto back = Vocabulary::fromJson(juce::JSON::parse(juce::JSON::toString(v.toJson())), error);
    ASSERT_TRUE(back.has_value()) << error;
    EXPECT_EQ(back->colourOf(1), 4);
    EXPECT_EQ(back->colourOf(2), tags::noColour);
    EXPECT_EQ(back->colourOf(0), 0);
    EXPECT_EQ(back->groups()[0].order, tags::Order::az);
    EXPECT_EQ(back->groups()[1].order, tags::Order::manual);
    EXPECT_TRUE(back->isHidden("ROLLING"));
}

TEST(Tags, AnOldFileWithoutTheNewFieldsReadsAsBefore)
{
    juce::String error;
    const auto v = Vocabulary::fromJson(
        juce::JSON::parse("{\"version\": 1, \"groups\": [{\"name\": \"Genre\", \"tags\": [\"House\"]}]}"), error);
    ASSERT_TRUE(v.has_value()) << error;
    EXPECT_EQ(v->colourOf(0), 0);
    EXPECT_EQ(v->groups()[0].order, tags::Order::manual);
    EXPECT_TRUE(v->hiddenTags().isEmpty());
}

TEST(Tags, RenameAGroupKeepsTheRules)
{
    auto v = small();
    EXPECT_EQ(v.renameGroup(1, " Parts "), "");
    EXPECT_EQ(v.groups()[1].name, "Parts");
    EXPECT_EQ(v.renameGroup(1, "parts"), "") << "a case-only rename of the same group";
    EXPECT_NE(v.renameGroup(1, "genre"), "");
    EXPECT_NE(v.renameGroup(1, tags::freeGroupName), "");
    EXPECT_NE(v.renameGroup(1, "a,b"), "");
    EXPECT_NE(v.renameGroup(9, "x"), "");
}

TEST(Tags, GroupsMoveByOneAndAreRemoved)
{
    auto v = small();
    EXPECT_TRUE(v.moveGroup(2, -1));
    EXPECT_EQ(v.groups()[1].name, "Situation");
    EXPECT_FALSE(v.moveGroup(0, -1)) << "already first";
    EXPECT_FALSE(v.moveGroup(2, 1)) << "already last";
    EXPECT_EQ(v.colourOf(1), 2) << "the colour by position moves with its group";
    EXPECT_TRUE(v.removeGroup(0));
    EXPECT_EQ(v.groups().size(), 2u);
    EXPECT_FALSE(v.removeGroup(5));
}

TEST(Tags, TagsAreRenamedMovedAndRemoved)
{
    auto v = small();
    EXPECT_EQ(v.renameTag("vocal", "Vocals"), "");
    EXPECT_EQ(v.groups()[1].tags, list({"Vocals", "Pads"}));
    EXPECT_EQ(v.renameTag("Vocals", "VOCALS"), "") << "case only";
    EXPECT_NE(v.renameTag("VOCALS", "peak"), "") << "a tag of another group";
    EXPECT_NE(v.renameTag("VOCALS", "Pads"), "") << "a tag of the same group: a merge, not a rename";
    EXPECT_NE(v.renameTag("nothing", "x"), "");

    EXPECT_TRUE(v.moveTag("Pads", -1));
    EXPECT_EQ(v.groups()[1].tags, list({"Pads", "VOCALS"}));
    EXPECT_FALSE(v.moveTag("Pads", -1));

    EXPECT_EQ(v.moveTagTo("Pads", 2), "");
    EXPECT_EQ(v.groups()[1].tags, list({"VOCALS"}));
    EXPECT_EQ(v.groups()[2].tags, list({"Peak", "Chill", "Pads"}));
    EXPECT_NE(v.moveTagTo("Pads", 2), "") << "already there";

    EXPECT_TRUE(v.removeTag("chill"));
    EXPECT_EQ(v.groupOf("Chill"), -1);
    EXPECT_FALSE(v.removeTag("Chill"));
}

TEST(Tags, AnAddedTagIsNoLongerHidden)
{
    auto v = small();
    v.hide("rolling");
    EXPECT_EQ(v.addTag(0, "Rolling"), "");
    EXPECT_FALSE(v.isHidden("rolling"));
}

TEST(Tags, UsageCountsTracksAnyCase)
{
    const auto lib = library();
    EXPECT_EQ(tags::usage(lib, "peak"), 3);
    EXPECT_EQ(tags::usage(lib, "Vocal"), 0);
}

TEST(Tags, TheGroupsOrderManualAzOrMostUsed)
{
    tags::Group g{"Genre", list({"Techno", "deep House", "Melodic"})};
    const auto lib = std::vector<juce::StringArray>{list({"Melodic"}), list({"Melodic", "Techno"}), list({"melodic"})};
    EXPECT_EQ(tags::ordered(g, lib), list({"Techno", "deep House", "Melodic"}));
    g.order = tags::Order::az;
    EXPECT_EQ(tags::ordered(g, lib), list({"deep House", "Melodic", "Techno"}));
    g.order = tags::Order::mostUsed;
    EXPECT_EQ(tags::ordered(g, lib), list({"Melodic", "Techno", "deep House"})) << "ties keep the manual order";
}

TEST(Tags, FilterGroupsShowTheGroupsOrder)
{
    auto v = small();
    v.setOrder(0, tags::Order::az);
    v.setOrder(1, tags::Order::mostUsed);
    const auto groups = tags::filterGroups(v, library());
    EXPECT_EQ(groups[0].tags, list({"Deep House", "Melodic", "Techno"}));
    EXPECT_EQ(groups[1].tags, list({"Pads", "Vocal"}));
}

TEST(Tags, AGroupsDotColourIsItsOwnOrItsPlace)
{
    tags::Group g{"Genre", list({"House"})};
    EXPECT_EQ(tags::shownColour(g, 3), 3) << "no choice made: its place";
    g.colour = 5;
    EXPECT_EQ(tags::shownColour(g, 3), 5);
    g.colour = tags::noColour;
    EXPECT_EQ(tags::shownColour(g, 3), tags::noColour);
}

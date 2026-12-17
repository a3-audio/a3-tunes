// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
// EDIT > TAGS (mockup tunes-tags-2026-12-17, 1): the selected deck's track's tags as chips in group tiles.
#include "TinyA3mkv.h"
#include "UiTestImages.h"
#include "ui/Palette.h"
#include "ui/TagsPage.h"

#include <gtest/gtest.h>

namespace
{
tags::Vocabulary small()
{
    return tags::Vocabulary({{"Genre", juce::StringArray{"Deep House", "Melodic", "Techno"}},
                             {"Components", juce::StringArray{"Vocal", "Pads"}},
                             {"Situation", juce::StringArray{"Peak", "Chill"}}});
}

std::shared_ptr<const LoadedTrack> trackWith(juce::StringArray myTags, const juce::String& genre = {})
{
    auto track = std::make_shared<LoadedTrack>();
    track->file = juce::File("/lib/glow.a3mkv");
    track->open.status = a3t::Status::ok;
    track->open.data.track.title = "Glow";
    track->open.data.track.myTags = myTags;
    track->open.data.track.genre = genre;
    return track;
}

struct Page
{
    TagsPage page;
    std::vector<juce::StringArray> asked;
    std::vector<tags::Vocabulary> vocabularies;

    explicit Page(juce::StringArray myTags = {"Deep House", "Peak", "rolling"}, const juce::String& genre = {})
    {
        page.setSize(1900, 900);
        page.setLineHeight(26);
        page.setVocabulary(small());
        page.setTrack(trackWith(myTags, genre), true);
        page.onTagsChanged = [this](juce::StringArray tags) { asked.push_back(tags); };
        page.onVocabularyChanged = [this](const tags::Vocabulary& v) { vocabularies.push_back(v); };
    }
};
} // namespace

TEST(TagsPage, LitChipsAreTheTracksTags)
{
    Page p;
    ASSERT_NE(p.page.chip("Deep House"), nullptr);
    EXPECT_TRUE(p.page.chip("Deep House")->isOn());
    EXPECT_TRUE(p.page.chip("Peak")->isOn());
    EXPECT_FALSE(p.page.chip("Techno")->isOn());
    EXPECT_EQ(p.page.thisTrackTags(), (juce::StringArray{"Deep House", "Peak"}));
    EXPECT_EQ(p.page.freeText().getText(), "rolling") << "the free text keeps working";
}

// A tap asks the owner to write the toggled tags; the page shows them once the owner says they are saved.
TEST(TagsPage, ATapAsksForTheToggledTags)
{
    Page p;
    p.page.tap("Techno");
    ASSERT_EQ(p.asked.size(), 1u);
    EXPECT_EQ(p.asked[0], (juce::StringArray{"Deep House", "Peak", "rolling", "Techno"}));
    EXPECT_FALSE(p.page.chip("Techno")->isOn()) << "not before it is saved";
    p.page.setMyTags(p.asked[0]);
    EXPECT_TRUE(p.page.chip("Techno")->isOn());

    p.page.tap("Peak");
    EXPECT_EQ(p.asked.back(), (juce::StringArray{"Deep House", "rolling", "Techno"}));
}

TEST(TagsPage, AChipClickTapsIt)
{
    Page p;
    p.page.chip("Vocal")->triggerClick();
    juce::MessageManager::getInstance()->runDispatchLoopUntil(30);
    ASSERT_EQ(p.asked.size(), 1u);
    EXPECT_TRUE(p.asked[0].contains("Vocal"));
}

TEST(TagsPage, FreeTextReplacesOnlyTheFreeTags)
{
    Page p;
    p.page.typeFreeText("warm, late");
    ASSERT_EQ(p.asked.size(), 1u);
    EXPECT_EQ(p.asked[0], (juce::StringArray{"Deep House", "Peak", "warm", "late"}));
}

TEST(TagsPage, ClearAllAsksForNoVocabularyTags)
{
    Page p;
    p.page.clearAllKey().triggerClick();
    juce::MessageManager::getInstance()->runDispatchLoopUntil(30);
    ASSERT_EQ(p.asked.size(), 1u);
    EXPECT_EQ(p.asked[0], juce::StringArray{"rolling"}) << "the free text stays";
}

// + tag adds to the group's vocabulary and sets it on the track; + GROUP adds an empty group.
TEST(TagsPage, PlusTagAndPlusGroupGrowTheVocabulary)
{
    Page p;
    ASSERT_TRUE(p.page.addTagChip(1).isVisible());
    p.page.startAdding(1);
    EXPECT_TRUE(p.page.nameField().isVisible());
    p.page.typeName("Bassline");
    ASSERT_EQ(p.vocabularies.size(), 1u);
    EXPECT_EQ(p.vocabularies[0].groupOf("Bassline"), 1);
    ASSERT_EQ(p.asked.size(), 1u);
    EXPECT_TRUE(p.asked[0].contains("Bassline"));
    EXPECT_FALSE(p.page.nameField().isVisible());

    p.page.startAddingGroup();
    p.page.typeName("Vibe");
    ASSERT_EQ(p.vocabularies.size(), 2u);
    EXPECT_EQ(p.vocabularies[1].groupNamed("Vibe"), 3);
    EXPECT_EQ(p.asked.size(), 1u) << "a group sets nothing";

    p.page.startAdding(0);
    p.page.typeName("peak");
    EXPECT_EQ(p.vocabularies.size(), 2u) << "a duplicate is refused";
}

TEST(TagsPage, EditTagsAsksForTheTagEditor)
{
    Page p;
    int asked = 0;
    p.page.onEditTags = [&] { ++asked; };
    EXPECT_TRUE(p.page.editTagsKey().isVisible());
    EXPECT_TRUE(p.page.editTagsKey().isEnabled());
    p.page.editTagsKey().triggerClick();
    juce::MessageManager::getInstance()->runDispatchLoopUntil(30);
    EXPECT_EQ(asked, 1);
}

// The genre field's styles (Discogs's, from `a3tunes enrich`) are offered in Genre, never set by themselves.
TEST(TagsPage, GenreStylesAreSuggestionsToTap)
{
    Page p({"Melodic"}, "Deep House, Garage, Melodic");
    auto* garage = p.page.suggestionChip("Garage");
    ASSERT_NE(garage, nullptr);
    EXPECT_EQ(garage->kind(), TagChip::Kind::suggestion);
    EXPECT_NE(p.page.suggestionChip("Deep House"), nullptr);
    EXPECT_EQ(p.page.suggestionChip("Melodic"), nullptr) << "set already";
    EXPECT_TRUE(p.asked.empty()) << "nothing set by itself";

    p.page.takeSuggestion("Garage");
    ASSERT_EQ(p.vocabularies.size(), 1u);
    EXPECT_EQ(p.vocabularies[0].groupOf("Garage"), 0);
    ASSERT_EQ(p.asked.size(), 1u);
    EXPECT_EQ(p.asked[0], (juce::StringArray{"Melodic", "Garage"}));
}

TEST(TagsPage, AReadOnlyTrackTapsNothing)
{
    Page p;
    p.page.setTrack(trackWith({"Peak"}), false);
    p.page.tap("Techno");
    EXPECT_TRUE(p.asked.empty());
    EXPECT_FALSE(p.page.chip("Techno")->isEnabled());
}

TEST(TagsPage, Paints)
{
    Page p;
    const auto image = p.page.createComponentSnapshot(p.page.getLocalBounds());
    const auto techno = p.page.chip("Techno")->getBounds();
    ASSERT_FALSE(techno.isEmpty());
    EXPECT_GT(uitest::pixelsUnlike(image, techno, palette::key), 10) << "the chip's name";
    const auto deep = p.page.chip("Deep House")->getBounds();
    EXPECT_GT(uitest::pixelsUnlike(image, deep, palette::key), deep.getWidth() * deep.getHeight() / 2)
        << "a lit chip is orange";
    EXPECT_GT(uitest::pixelsUnlike(image, p.page.thisTrackArea(), palette::panel), 100);
}

// Review M5: a group with more tags than the page's height scrolls; "+ tag" stays reachable.
TEST(TagsPage, TilesScrollInsteadOfDroppingChips)
{
    juce::StringArray many;
    for (int i = 0; i < 120; ++i)
        many.add("Tag number " + juce::String(i));
    TagsPage page;
    page.setSize(1200, 400);
    page.setLineHeight(26);
    page.setVocabulary(tags::Vocabulary({{"Genre", many}, {"Situation", juce::StringArray{"Peak"}}}));
    page.setTrack(trackWith({"Peak"}), true);
    EXPECT_GT(page.tileContent().getHeight(), page.tileViewport().getHeight()) << "taller than the view: it scrolls";
    for (const auto& tag : many)
    {
        ASSERT_NE(page.chip(tag), nullptr);
        EXPECT_FALSE(page.chip(tag)->getBounds().isEmpty()) << tag;
    }
    EXPECT_FALSE(page.addTagChip(0).getBounds().isEmpty());
    EXPECT_TRUE(page.addTagChip(0).isVisible());
    EXPECT_FALSE(page.addTagChip(1).getBounds().isEmpty());
    EXPECT_FALSE(page.addGroupChip().getBounds().isEmpty());
}

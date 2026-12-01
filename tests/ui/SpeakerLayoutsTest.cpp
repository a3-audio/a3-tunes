// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
// The speaker layouts Tunes offers: a3-core's variants as the Core walks them, then Tunes' own.
#include "ui/SpeakerLayouts.h"
#include "SpeakerFixtures.h"
#include "TinyA3mkv.h"

#include <gtest/gtest.h>

TEST(SpeakerLayouts, TheyAreLookedForInTheCoresPlacesAndTunesOwn)
{
    const auto places = layoutPlacesIn(juce::File("/home/dj"));
    EXPECT_EQ(places.coreUser, juce::File("/home/dj/.config/a3/engine/spatial"));
    EXPECT_EQ(places.coreInstalled, juce::File("/usr/share/a3-engine/spatial"));
    EXPECT_EQ(places.tunes, juce::File("/home/dj/.config/a3-tunes/layouts"));
    const auto none = layoutPlacesIn({});
    EXPECT_EQ(none.coreUser, juce::File());
    EXPECT_EQ(none.coreInstalled, juce::File());
    EXPECT_EQ(none.tunes, juce::File());
}

TEST(SpeakerLayouts, AMachineWithoutCoreAndWithoutItsOwnHasNone)
{
    tiny::TempDir temp;
    const auto places = speakerfix::emptyPlaces(temp.dir);
    EXPECT_TRUE(findSpeakerLayouts(places).empty());
    EXPECT_TRUE(findSpeakerLayouts({}).empty());
}

TEST(SpeakerLayouts, CoresFirstInItsOrderThenTunesOwn)
{
    tiny::TempDir temp;
    const auto places = speakerfix::emptyPlaces(temp.dir);
    speakerfix::copyLayout("default-4.1", places.coreInstalled);
    speakerfix::copyLayout("booth-6.1", places.coreUser.getChildFile("room"));
    speakerfix::copyLayout("booth-6.1", places.tunes.getChildFile("studio"));
    speakerfix::copyLayout("default-4.1", places.tunes.getChildFile("cube"));
    places.tunes.getChildFile("cube/variant.json").replaceWithText("{\"name\": \"My cube\"}");

    const auto found = findSpeakerLayouts(places);
    ASSERT_EQ(found.size(), 4u);
    EXPECT_EQ(found[0].directory, places.coreInstalled);
    EXPECT_EQ(found[0].name, "Default 4.1");
    EXPECT_TRUE(found[0].fromCore);
    EXPECT_EQ(found[0].outputs, 5);
    EXPECT_EQ(found[0].describe(), "Default 4.1 (5 outputs, A3 Core)");

    EXPECT_EQ(found[1].directory, places.coreUser.getChildFile("room"));
    EXPECT_EQ(found[1].name, "room") << "a Core user variant goes by its folder name, as on the Core";
    EXPECT_TRUE(found[1].fromCore);
    EXPECT_EQ(found[1].outputs, 7) << "sub and six tops";

    EXPECT_EQ(found[2].directory, places.tunes.getChildFile("cube"));
    EXPECT_EQ(found[2].name, "My cube");
    EXPECT_FALSE(found[2].fromCore);
    EXPECT_EQ(found[2].describe(), "My cube (5 outputs, A3 Tunes)");
    EXPECT_EQ(found[3].name, "Booth 6.1");
    for (const auto& layout : found)
        EXPECT_TRUE(layout.problem.isEmpty()) << layout.problem;
}

TEST(SpeakerLayouts, AnUnreadableLayoutIsListedWithItsReason)
{
    tiny::TempDir temp;
    const auto places = speakerfix::emptyPlaces(temp.dir);
    const auto broken = places.tunes.getChildFile("broken");
    speakerfix::copyLayout("default-4.1", broken);
    ASSERT_TRUE(broken.getChildFile("main.parameters.json").deleteFile());

    const auto found = findSpeakerLayouts(places);
    ASSERT_EQ(found.size(), 1u);
    EXPECT_EQ(found[0].outputs, 0);
    EXPECT_TRUE(found[0].problem.startsWith("main.parameters.json: file is missing")) << found[0].problem;
    EXPECT_TRUE(found[0].describe().contains("cannot be read")) << found[0].describe();
}

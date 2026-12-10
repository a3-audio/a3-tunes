// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
// OUTPUT's MAIN and BOOTH chapters: one component, built the same for both zones.
#include "ui/ZoneChapter.h"

#include <gtest/gtest.h>

#include <juce_gui_basics/juce_gui_basics.h>

namespace
{
std::vector<SpeakerLayout> twoLayouts()
{
    SpeakerLayout core{juce::File("/core/default"), "Default 4.1", true, 5, {}};
    SpeakerLayout own{juce::File("/tunes/club"), "Club", false, 7, {}};
    return {core, own};
}

struct ZoneChapterTest : ::testing::Test
{
    juce::ScopedJuceInitialiser_GUI gui;
    ZoneChapter chapter{"MAIN"};
    juce::File chosenLayout{"/unset"};
    std::optional<bool> chosenSub;
    std::optional<float> chosenCrossover;

    void SetUp() override
    {
        chapter.onLayout = [this](const juce::File& layout) { chosenLayout = layout; };
        chapter.onSub = [this](bool on) { chosenSub = on; };
        chapter.onCrossover = [this](float hz) { chosenCrossover = hz; };
    }

    ZoneChapter::Shown shown(ZoneSettings settings, std::optional<SpeakerDecoder::Facts> facts = SpeakerDecoder::Facts{true, 150.0f})
    {
        return {twoLayouts(), settings, "Default 4.1", facts, true};
    }
};
} // namespace

// "Default" first (what the zone takes without a choice, named), then every layout; the saved one shown.
TEST_F(ZoneChapterTest, TheDefaultComesFirstThenTheLayouts)
{
    chapter.show(shown({}));
    EXPECT_EQ(chapter.layoutChoices(),
              juce::StringArray({"Default (Default 4.1)", "Default 4.1 (5 outputs, A3 Core)", "Club (7 outputs, A3 Tunes)"}));
    EXPECT_EQ(chapter.shownLayout(), 0);
    chapter.show(shown({juce::File("/tunes/club"), true, 0.0f}));
    EXPECT_EQ(chapter.shownLayout(), 2);

    chapter.chooseLayout(1);
    EXPECT_EQ(chosenLayout, juce::File("/core/default"));
    chapter.chooseLayout(0);
    EXPECT_EQ(chosenLayout, juce::File()) << "Default: no folder saved";
}

// The Subwoofer box acts only where the layout has a sub; the crossover only while a sub plays.
TEST_F(ZoneChapterTest, SubAndCrossoverActOnlyWhereThereIsASub)
{
    chapter.show(shown({}));
    EXPECT_TRUE(chapter.subShown());
    EXPECT_TRUE(chapter.subSelectable());
    EXPECT_TRUE(chapter.crossoverSelectable());

    chapter.show(shown({juce::File(), false, 0.0f}));
    EXPECT_FALSE(chapter.subShown());
    EXPECT_TRUE(chapter.subSelectable());
    EXPECT_FALSE(chapter.crossoverSelectable()) << "no sub plays: nothing to cross over to";

    chapter.show(shown({}, SpeakerDecoder::Facts{false, 80.0f}));
    EXPECT_FALSE(chapter.subShown()) << "the layout has none";
    EXPECT_FALSE(chapter.subSelectable());
    EXPECT_FALSE(chapter.crossoverSelectable());

    chapter.show(shown({}, std::nullopt));
    EXPECT_FALSE(chapter.subSelectable()) << "a layout that cannot be read";
    EXPECT_FALSE(chapter.crossoverSelectable());

    chapter.show(shown({}));
    chapter.chooseSub(false);
    EXPECT_EQ(chosenSub, false);
}

// Crossover at 0 shows the layout's own; a value of its own is shown as saved; turning it reports Hz in
// IEM's range; the layout's own value again is saved as 0 (it follows the layout).
TEST_F(ZoneChapterTest, TheCrossoverShowsTheLayoutsOwnUntilOneIsChosen)
{
    chapter.show(shown({}));
    EXPECT_FLOAT_EQ(chapter.crossoverShown(), 150.0f);
    EXPECT_TRUE(chapter.crossoverIsTheLayouts());
    chapter.show(shown({juce::File(), true, 90.0f}));
    EXPECT_FLOAT_EQ(chapter.crossoverShown(), 90.0f);
    EXPECT_FALSE(chapter.crossoverIsTheLayouts());

    chapter.chooseCrossover(120.0f);
    EXPECT_EQ(chosenCrossover, 120.0f);
    chapter.chooseCrossover(1000.0f);
    EXPECT_EQ(chosenCrossover, (float)highestCrossoverHz) << "kept in IEM's range";
    chapter.chooseCrossover(150.0f);
    EXPECT_EQ(chosenCrossover, 0.0f) << "the layout's own: saved as 0";
}

// Without the outputs (no ZoneOutputs) nothing can be chosen.
TEST_F(ZoneChapterTest, NothingIsSelectableWhenNotAvailable)
{
    auto s = shown({});
    s.available = false;
    chapter.show(s);
    EXPECT_FALSE(chapter.layoutSelectable());
    EXPECT_FALSE(chapter.subSelectable());
    EXPECT_FALSE(chapter.crossoverSelectable());
}

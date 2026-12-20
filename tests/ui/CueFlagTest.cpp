// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "ui/CueFlag.h"
#include "ui/Palette.h"
#include "ColourDifference.h"
#include "CueRoles.h"

#include <gtest/gtest.h>

namespace
{
constexpr float h = 20.0f;
const juce::Rectangle<float> twoRows{0.0f, 0.0f, 1000.0f, 2.0f * h};
const juce::Rectangle<float> oneRow{0.0f, 0.0f, 1000.0f, h};

cueflag::Mark mark(float x, const char* label = "A", const char* name = "")
{
    return {x, label, juce::Colour(0xff28e214), name};
}

bool overlap(const juce::Rectangle<float>& a, const juce::Rectangle<float>& b)
{
    return a.intersects(b) && a.getIntersection(b).getWidth() > 0.01f && a.getIntersection(b).getHeight() > 0.01f;
}
} // namespace

TEST(CueFlag, AFlagStandsAtItsLineInTheTopRowAndIsNoHairline)
{
    const auto placed = cueflag::layout({mark(100.0f)}, twoRows, h);
    ASSERT_EQ(placed.size(), 1u);
    EXPECT_FLOAT_EQ(placed[0].lineX, 100.0f);
    EXPECT_FLOAT_EQ(placed[0].box.getX(), 100.0f) << "the flag hangs to the right of its line";
    EXPECT_FLOAT_EQ(placed[0].box.getY(), 0.0f);
    EXPECT_FLOAT_EQ(placed[0].box.getHeight(), h);
    EXPECT_GE(placed[0].box.getWidth(), h * cueflag::letterWidthShare - 0.01f);
    EXPECT_EQ(placed[0].row, 0);
}

TEST(CueFlag, AFlagAtTheRightEdgeHangsLeftOfItsLine)
{
    const auto placed = cueflag::layout({mark(995.0f)}, twoRows, h);
    ASSERT_EQ(placed.size(), 1u);
    EXPECT_FLOAT_EQ(placed[0].box.getRight(), 995.0f);
    EXPECT_FLOAT_EQ(placed[0].lineX, 995.0f);
}

TEST(CueFlag, TwoCloseFlagsStaggerIntoTheSecondRow)
{
    const auto placed = cueflag::layout({mark(100.0f, "A"), mark(105.0f, "B")}, twoRows, h);
    ASSERT_EQ(placed.size(), 2u);
    EXPECT_EQ(placed[0].row, 0);
    EXPECT_EQ(placed[1].row, 1);
    EXPECT_FLOAT_EQ(placed[1].box.getY(), h);
    EXPECT_FLOAT_EQ(placed[1].box.getX(), 105.0f) << "a staggered flag keeps to its line";
    EXPECT_FALSE(overlap(placed[0].box, placed[1].box));
}

TEST(CueFlag, FlagsFarApartShareTheTopRow)
{
    const auto placed = cueflag::layout({mark(100.0f), mark(300.0f)}, twoRows, h);
    EXPECT_EQ(placed[0].row, 0);
    EXPECT_EQ(placed[1].row, 0);
}

TEST(CueFlag, WithNoRowFreeAFlagIsPushedRightAndNoLetterIsHidden)
{
    const std::vector<cueflag::Mark> marks{mark(100.0f, "A"), mark(103.0f, "B"), mark(106.0f, "C"), mark(109.0f, "D")};
    const auto placed = cueflag::layout(marks, twoRows, h);
    ASSERT_EQ(placed.size(), marks.size());
    for (size_t i = 0; i < placed.size(); ++i)
    {
        EXPECT_FLOAT_EQ(placed[i].lineX, marks[i].x) << "the line stays at the cue's time";
        for (size_t j = i + 1; j < placed.size(); ++j)
            EXPECT_FALSE(overlap(placed[i].box, placed[j].box)) << i << " and " << j;
    }
    EXPECT_GT(placed[2].box.getX(), 106.0f) << "C is pushed right, beside A";
}

TEST(CueFlag, AOneRowBandPushesInsteadOfStaggering)
{
    const auto placed = cueflag::layout({mark(100.0f), mark(104.0f)}, oneRow, h);
    EXPECT_EQ(placed[1].row, 0);
    EXPECT_FALSE(overlap(placed[0].box, placed[1].box));
}

TEST(CueFlag, TheOrderOfTheMarksIsKeptWhateverTheirTimes)
{
    const auto placed = cueflag::layout({mark(500.0f, "B"), mark(100.0f, "A")}, twoRows, h);
    EXPECT_FLOAT_EQ(placed[0].lineX, 500.0f);
    EXPECT_FLOAT_EQ(placed[1].lineX, 100.0f);
}

TEST(CueFlag, ANameShowsOnlyWhereThereIsRoom)
{
    const auto alone = cueflag::layout({mark(100.0f, "A", "DROP"), mark(600.0f, "B", "BREAK")}, oneRow, h);
    EXPECT_TRUE(alone[0].named);
    EXPECT_GT(alone[0].box.getWidth(), h * 2.0f) << "the flag holds the name";
    const auto crowded = cueflag::layout({mark(100.0f, "A", "DROP"), mark(100.0f + h * 1.5f, "B", "BREAK")}, oneRow, h);
    EXPECT_FALSE(crowded[0].named) << "B is too near: A keeps to its letter";
    EXPECT_FALSE(overlap(crowded[0].box, crowded[1].box));
}

TEST(CueFlag, TheInkIsDarkOnLightColoursAndLightOnDarkOnes)
{
    EXPECT_EQ(cueflag::inkOn(juce::Colour(0xffffe600)), palette::background);
    EXPECT_EQ(cueflag::inkOn(juce::Colours::white), palette::background);
    EXPECT_EQ(cueflag::inkOn(juce::Colour(0xff102080)), palette::text);
    EXPECT_EQ(cueflag::inkOn(juce::Colour(0xff202020)), palette::text);
}

TEST(CueFlag, EveryRoleColourCarriesItsLetterLegibly)
{
    using cueroles::Role;
    for (const auto role : {Role::intro, Role::phrase, Role::build, Role::drop, Role::breakdown, Role::outro})
    {
        const auto fill = juce::Colour(cueroles::colourOf(role));
        EXPECT_GE(colourdiff::contrastRatio(fill.getARGB(), cueflag::inkOn(fill).getARGB()), 4.0) << cueroles::nameOf(role);
    }
}

TEST(CueFlag, APaintedFlagShowsItsColourAndItsLetter)
{
    juce::Image image(juce::Image::RGB, 200, 40, true);
    {
        juce::Graphics g(image);
        g.fillAll(palette::panel);
        const cueflag::Mark m{50.0f, "D", juce::Colour(0xffff2d2d), {}};
        const auto placed = cueflag::layout({m}, {0.0f, 0.0f, 200.0f, 40.0f}, 20.0f);
        cueflag::paint(g, m, placed[0], 0.0f, 40.0f);
    }
    int red = 0, ink = 0;
    for (int y = 0; y < 20; ++y)
        for (int x = 50; x < 68; ++x)
        {
            const auto c = image.getPixelAt(x, y);
            if (c.getRed() > 200 && c.getGreen() < 90)
                ++red;
            if (c.getRed() < 60 && c.getGreen() < 60 && c.getBlue() < 60)
                ++ink;
        }
    EXPECT_GT(red, 100) << "the flag in the cue's colour";
    EXPECT_GT(ink, 10) << "the letter in dark ink on it";
    const auto below = image.getPixelAt(50, 35);
    EXPECT_GT(below.getRed(), 120) << "the line runs down the strip";
}

// A later cue's line runs under an earlier cue's flag, never through its letter (paintAll: lines, then flags).
TEST(CueFlag, NoLineRunsThroughAnotherCuesFlag)
{
    juce::Image image(juce::Image::RGB, 300, 40, true);
    const std::vector<cueflag::Mark> marks{{50.0f, "E", juce::Colour(0xff3a6cff), "BREAK"},
                                           {60.0f, "F", juce::Colour(0xffff2d2d), "DROP"}};
    const auto placed = cueflag::layout(marks, {0.0f, 0.0f, 300.0f, 40.0f}, 20.0f);
    ASSERT_EQ(placed[1].row, 1) << "F staggers under E";
    ASSERT_TRUE(placed[0].box.contains(60.0f, 10.0f)) << "F's line crosses E's flag";
    {
        juce::Graphics g(image);
        g.fillAll(palette::panel);
        cueflag::paintAll(g, marks, placed, 0.0f, 40.0f);
    }
    int red = 0;
    for (int y = 2; y < 18; ++y)
        for (int x = 59; x <= 61; ++x)
            if (const auto c = image.getPixelAt(x, y); c.getRed() > 200 && c.getBlue() < 120)
                ++red;
    EXPECT_EQ(red, 0) << "E's flag lies over F's line";
}

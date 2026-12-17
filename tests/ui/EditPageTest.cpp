// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
// The EDIT page under the header (mockup tunes-edit-workflow, approved 2026-12-17), top to bottom: the toolbar across
// the full width; the polar view with its view bar under it at the left and the stem lanes at the right; the workflow
// row of eight tiles (1 EVENT .. 7 NEXT, then HOTCUES with LISTEN EVENT); the deck select bar last. One style for all.
#include "ui/EditPage.h"

#include <gtest/gtest.h>

namespace
{
using Rect = juce::Rectangle<int>;
struct Size
{
    int width, height;
};
// What the window leaves the page under its header (less the status line) at the laptop's sizes.
const Size sizes[] = {{1366, 680}, {1440, 800}, {1920, 990}};
constexpr int line = 26;

std::vector<Rect> parts(const editpage::Layout& l)
{
    std::vector<Rect> out{l.toolbar, l.sphere, l.viewBar, l.laneControls, l.strip, l.deckBar[0], l.deckBar[1]};
    out.insert(out.end(), l.workflow.begin(), l.workflow.end());
    return out;
}

// The mockup's tile widths at 1920 (its 1884 wide row): what each tile's share of the row is measured against.
constexpr std::array<double, editpage::tiles> mockupWidths{176, 236, 210, 330, 150, 330, 150, 246};
} // namespace

TEST(EditPage, EveryPartLiesInThePageAndNothingOverlaps)
{
    for (const auto size : sizes)
    {
        const Rect page(0, 0, size.width, size.height);
        const auto l = editpage::layoutFor(page, line);
        const auto rects = parts(l);
        for (size_t i = 0; i < rects.size(); ++i)
        {
            EXPECT_FALSE(rects[i].isEmpty()) << i << " at " << size.width;
            EXPECT_TRUE(page.contains(rects[i])) << i << " at " << size.width;
            for (size_t j = i + 1; j < rects.size(); ++j)
                EXPECT_FALSE(rects[i].intersects(rects[j])) << i << " and " << j << " at " << size.width;
        }
        const auto hotcue = l.tile(editpage::Tile::hotcue);
        EXPECT_TRUE(hotcue.contains(l.hotcuePads)) << size.width;
        EXPECT_TRUE(hotcue.contains(l.listen)) << size.width;
        EXPECT_LT(l.hotcuePads.getBottom(), l.listen.getY()) << "LISTEN EVENT under the pads";
    }
}

TEST(EditPage, TheBarsRunTopToBottomInTheMockupsOrder)
{
    const Rect page(0, 0, 1920, 990);
    const auto l = editpage::layoutFor(page, line);
    EXPECT_EQ(l.toolbar.getY(), page.getY()) << "the toolbar first";
    EXPECT_LT(l.toolbar.getBottom(), l.sphere.getY());
    EXPECT_LT(l.toolbar.getBottom(), l.strip.getY());
    EXPECT_LT(l.sphere.getBottom(), l.viewBar.getY()) << "the view bar under the polar view";
    for (const auto& tile : l.workflow)
    {
        EXPECT_LT(l.viewBar.getBottom(), tile.getY()) << "the workflow row under the polar column";
        EXPECT_EQ(tile.getY(), l.workflow[0].getY()) << "one row";
        EXPECT_EQ(tile.getHeight(), l.workflow[0].getHeight());
        EXPECT_LT(tile.getBottom(), l.deckBar[0].getY());
    }
    for (size_t i = 1; i < l.workflow.size(); ++i)
        EXPECT_EQ(l.workflow[i].getX(), l.workflow[i - 1].getRight() + l.gap) << "left to right, a gap between: " << i;
    EXPECT_EQ(l.workflow.front().getX(), l.gap);
    EXPECT_EQ(l.workflow.back().getRight(), page.getRight() - l.gap) << "the row runs the full width";
    EXPECT_EQ(l.deckBar[0].getY(), l.deckBar[1].getY());
    EXPECT_LT(l.deckBar[0].getRight(), l.deckBar[1].getX()) << "A at the left, B at the right";
    EXPECT_EQ(l.deckBar[1].getBottom(), page.getBottom() - l.gap) << "the last bar";
    EXPECT_LT(l.laneControls.getRight(), l.strip.getX() + 1) << "the stems' G W M S at the lanes' left";
    EXPECT_GT(l.laneControls.getX(), l.viewBar.getRight()) << "right of the polar column";
}

TEST(EditPage, AllBarsShareOneStyle)
{
    for (const auto size : sizes)
    {
        const auto l = editpage::layoutFor(Rect(0, 0, size.width, size.height), line);
        EXPECT_EQ(l.toolbar.getHeight(), l.barHeight);
        EXPECT_EQ(l.viewBar.getHeight(), l.barHeight);
        EXPECT_EQ(l.deckBar[0].getHeight(), l.barHeight);
        EXPECT_EQ(l.barHeight, l.keys.height + 2 * l.keys.gap) << "a key and a key gap above and below it";
        EXPECT_EQ(l.toolbar.getWidth(), size.width - 2 * l.gap) << "the toolbar runs the full width";
        const auto& k = l.keys;
        EXPECT_EQ(l.workflow[0].getHeight(),
                  2 * k.padding + k.head + editpage::tileKeyRows * k.height + editpage::tileKeyRows * k.gap + k.foot)
            << "a head, five key rows and a foot line";
        EXPECT_GT(k.head, 0);
        EXPECT_GT(k.foot, 0);
        EXPECT_NEAR((double)l.keys.width / size.width, 70.0 / 1920.0, 0.002) << "a key: 70 wide at 1920";
        EXPECT_GT(l.keys.gap, 0);
        EXPECT_GT(l.keys.padding, l.keys.gap);
    }
}

TEST(EditPage, TheTilesTakeTheMockupsSharesOfTheRow)
{
    const auto l = editpage::layoutFor(Rect(0, 0, 1920, 990), line);
    double mockupTotal = 0.0, total = 0.0;
    for (size_t i = 0; i < l.workflow.size(); ++i)
    {
        mockupTotal += mockupWidths[i];
        total += l.workflow[i].getWidth();
    }
    for (size_t i = 0; i < l.workflow.size(); ++i)
        EXPECT_NEAR(l.workflow[i].getWidth() / total, mockupWidths[i] / mockupTotal, 0.002) << i;
    const auto pads = l.hotcuePads;
    EXPECT_GT(pads.getHeight(), editpage::hotcueRows * l.keys.gap) << "four rows of pads";
    EXPECT_EQ(l.listen.getHeight(), juce::roundToInt(editpage::listenKeys * (float)l.keys.height));
}

TEST(EditPage, ThePolarViewIsSquareAndAsTallAsTheLanesAllow)
{
    const auto l = editpage::layoutFor(Rect(0, 0, 1920, 990), line);
    EXPECT_EQ(l.sphere.getWidth(), l.sphere.getHeight());
    EXPECT_EQ(l.viewBar.getX(), l.gap);
    EXPECT_GE(l.sphere.getWidth(), l.viewBar.getWidth() - 2 * l.gap) << "nearly the column's width";
    EXPECT_GT(l.strip.getWidth(), 2 * l.viewBar.getWidth()) << "the lanes take most of the width";
    // The stem tile is half as high as the polar column (2026-12-12), at its top.
    const auto column = l.viewBar.getBottom() - l.strip.getY();
    EXPECT_NEAR(l.strip.getHeight(), column / 2, 2) << "the lanes: half the column";
    EXPECT_LE(l.strip.getY(), l.sphere.getY()) << "from its top";
    EXPECT_EQ(l.laneControls.getY(), l.strip.getY());
    EXPECT_EQ(l.laneControls.getHeight(), l.strip.getHeight());
}

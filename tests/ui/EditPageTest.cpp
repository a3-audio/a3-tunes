// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
// The EDIT page under the header (mockup tunes-edit-3d, approved 2026-12-12), top to bottom: the polar view
// with its view bar under it at the left and the stem lanes at the right; the toolbar across the full width;
// the settings box with the HOTCUE tile at its right; the deck select bar last. All bars share one style.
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
    return {l.sphere, l.viewBar, l.laneControls, l.strip, l.toolbar, l.settings, l.hotcue, l.deckBar[0], l.deckBar[1]};
}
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
    }
}

TEST(EditPage, TheBarsRunTopToBottomInTheMockupsOrder)
{
    const Rect page(0, 0, 1920, 990);
    const auto l = editpage::layoutFor(page, line);
    EXPECT_LT(l.sphere.getBottom(), l.viewBar.getY()) << "the view bar under the polar view";
    EXPECT_LT(l.viewBar.getBottom(), l.toolbar.getY());
    EXPECT_LT(l.strip.getBottom(), l.toolbar.getY());
    EXPECT_LT(l.toolbar.getBottom(), l.settings.getY());
    EXPECT_EQ(l.settings.getY(), l.hotcue.getY()) << "the HOTCUE tile beside the settings box";
    EXPECT_LT(l.settings.getRight(), l.hotcue.getX()) << "at its right";
    EXPECT_LT(l.settings.getBottom(), l.deckBar[0].getY());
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
        EXPECT_EQ(l.settings.getHeight(), 3 * l.keys.height + 2 * l.keys.gap + 2 * l.keys.padding) << "three key rows";
        EXPECT_GE(l.hotcue.getWidth(), 4 * l.keys.width + 3 * l.keys.gap + 2 * l.keys.padding) << "4 x 2 pads";
        EXPECT_NEAR((double)l.keys.width / size.width, 70.0 / 1920.0, 0.002) << "a key: 70 wide at 1920";
        EXPECT_GT(l.keys.gap, 0);
        EXPECT_GT(l.keys.padding, l.keys.gap);
    }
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

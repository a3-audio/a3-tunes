// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
// The EDIT page under the header (feedback 2026-12-18), top to bottom: the deck select bar; the stem lanes across the
// full width; the three viewers (TOP, SIDE, 3D) side by side with HOTCUES beside them; the toolbar; the workflow row of
// seven tiles (1 EVENT .. 7 NEXT). One style for all.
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
    std::vector<Rect> out{l.deckBar[0], l.deckBar[1], l.laneControls, l.strip, l.hotcue, l.toolbar};
    out.insert(out.end(), l.viewers.begin(), l.viewers.end());
    out.insert(out.end(), l.workflow.begin(), l.workflow.end());
    return out;
}

// The mockup's tile widths at 1920 (1 EVENT .. 7 NEXT): what each tile's share of the row is measured against.
constexpr std::array<double, editpage::tiles> mockupWidths{176, 236, 210, 330, 150, 330, 150};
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
        EXPECT_TRUE(l.hotcue.contains(l.hotcuePads)) << size.width;
        EXPECT_TRUE(l.hotcue.contains(l.listen)) << size.width;
        EXPECT_LT(l.hotcuePads.getBottom(), l.listen.getY()) << "LISTEN EVENT under the pads";
    }
}

// The selector bar sits right under the header (2026-12-18): the page's first bar, A at the left, B at the right.
TEST(EditPage, TheDeckSelectBarComesFirst)
{
    for (const auto size : sizes)
    {
        const Rect page(0, 0, size.width, size.height);
        const auto l = editpage::layoutFor(page, line);
        EXPECT_EQ(l.deckBar[0].getY(), page.getY()) << size.width;
        EXPECT_EQ(l.deckBar[0].getY(), l.deckBar[1].getY());
        EXPECT_LT(l.deckBar[0].getRight(), l.deckBar[1].getX()) << "A at the left, B at the right";
        for (const auto& r : parts(l))
            if (r != l.deckBar[0] && r != l.deckBar[1])
                EXPECT_GE(r.getY(), l.deckBar[0].getBottom() + l.gap) << "everything under it, " << size.width;
    }
}

// The lanes run the full width under the deck bar; the three viewers sit side by side under them, as large as each
// other, with HOTCUES at their right; then the toolbar and the workflow row.
TEST(EditPage, TheLanesRunTheFullWidthOverTheViewersAndTheHotCues)
{
    for (const auto size : sizes)
    {
        const Rect page(0, 0, size.width, size.height);
        const auto l = editpage::layoutFor(page, line);
        EXPECT_EQ(l.laneControls.getX(), page.getX() + l.gap) << "from the left edge";
        EXPECT_EQ(l.laneControls.getRight(), l.strip.getX()) << "the stems' G W M S at the lanes' left";
        EXPECT_EQ(l.strip.getRight(), page.getRight() - l.gap) << "to the right edge";
        EXPECT_EQ(l.laneControls.getY(), l.strip.getY());
        EXPECT_EQ(l.laneControls.getHeight(), l.strip.getHeight());

        const auto& v = l.viewers;
        for (size_t i = 0; i < v.size(); ++i)
        {
            EXPECT_GE(v[i].getY(), l.strip.getBottom() + l.gap) << "under the lanes: " << i;
            EXPECT_EQ(v[i].getY(), v[0].getY()) << "one row";
            EXPECT_EQ(v[i].getWidth(), v[0].getWidth()) << "as large as each other";
            EXPECT_EQ(v[i].getHeight(), v[0].getHeight());
        }
        EXPECT_EQ(v[0].getX(), page.getX() + l.gap);
        for (size_t i = 1; i < v.size(); ++i)
            EXPECT_EQ(v[i].getX(), v[i - 1].getRight() + l.gap) << "left to right: TOP, SIDE, 3D";
        EXPECT_EQ(l.viewer(editpage::Viewer::top), v[0]);
        EXPECT_EQ(l.viewer(editpage::Viewer::tilt), v[2]);

        EXPECT_EQ(l.hotcue.getX(), v.back().getRight() + l.gap) << "HOTCUES beside the viewers";
        EXPECT_EQ(l.hotcue.getY(), v[0].getY());
        EXPECT_EQ(l.hotcue.getHeight(), v[0].getHeight());
        EXPECT_EQ(l.hotcue.getRight(), page.getRight() - l.gap);

        EXPECT_GE(l.toolbar.getY(), v[0].getBottom() + l.gap) << "the tile area under the viewers";
        for (const auto& tile : l.workflow)
        {
            EXPECT_GE(tile.getY(), l.toolbar.getBottom() + l.gap);
            EXPECT_EQ(tile.getY(), l.workflow[0].getY()) << "one row";
            EXPECT_EQ(tile.getHeight(), l.workflow[0].getHeight());
        }
        for (size_t i = 1; i < l.workflow.size(); ++i)
            EXPECT_EQ(l.workflow[i].getX(), l.workflow[i - 1].getRight() + l.gap) << "left to right: " << i;
        EXPECT_EQ(l.workflow.front().getX(), l.gap);
        EXPECT_EQ(l.workflow.back().getRight(), page.getRight() - l.gap) << "the row runs the full width";
        EXPECT_EQ(l.workflow[0].getBottom(), page.getBottom() - l.gap) << "the last row";
    }
}

TEST(EditPage, AllBarsShareOneStyle)
{
    for (const auto size : sizes)
    {
        const auto l = editpage::layoutFor(Rect(0, 0, size.width, size.height), line);
        EXPECT_EQ(l.toolbar.getHeight(), l.barHeight);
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

// Between the deck bar and the toolbar, the lanes take their share of the height and the viewers the rest.
TEST(EditPage, TheLanesAndTheViewersShareTheHeight)
{
    for (const auto size : sizes)
    {
        const auto l = editpage::layoutFor(Rect(0, 0, size.width, size.height), line);
        const auto room = l.viewers[0].getBottom() - l.strip.getY() - l.gap;
        EXPECT_NEAR((double)l.strip.getHeight() / room, editpage::lanesShare, 0.01) << size.width;
        EXPECT_GT(l.viewers[0].getHeight(), l.strip.getHeight()) << "the viewers the larger part";
    }
}

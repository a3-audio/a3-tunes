// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
// The one selector of every list (ListRow.h) and the row the mouse is on (RowHover.h).
#include "ui/ListRow.h"
#include "ui/Palette.h"
#include "ui/RowHover.h"

#include <gtest/gtest.h>

#include <vector>

namespace
{
int sum(juce::Colour c)
{
    return c.getRed() + c.getGreen() + c.getBlue();
}

struct NumberedRows : juce::ListBoxModel
{
    int getNumRows() override { return 20; }
    void paintListBoxItem(int, juce::Graphics&, int, int, bool) override {}
};

constexpr int rowHeight = 20, headerHeight = 15;

struct HoveredList
{
    NumberedRows model;
    juce::ListBox list;
    RowHover hover{list};

    HoveredList()
    {
        list.setModel(&model);
        list.setRowHeight(rowHeight);
        auto header = std::make_unique<juce::Component>();
        header->setSize(100, headerHeight);
        list.setHeaderComponent(std::move(header));
        list.setSize(100, headerHeight + 5 * rowHeight);
        list.updateContent();
    }
    int at(int y)
    {
        hover.moveTo({10, y});
        return hover.row();
    }
};
} // namespace

TEST(ListRow, TheGroundSaysTheState)
{
    EXPECT_EQ(listrow::faceOf(false).ground, palette::well);
    EXPECT_EQ(listrow::faceOf(false).ink, palette::text);
    EXPECT_EQ(listrow::faceOf(false).sideInk, palette::textDim);
    EXPECT_EQ(listrow::faceOf(true).ground, juce::Colour(0xff3f4247));
    EXPECT_EQ(listrow::faceOf(true).ink, juce::Colours::white);
    EXPECT_EQ(listrow::faceOf(true).sideInk, palette::original) << "a count stays readable on the lighter ground";
    EXPECT_EQ(listrow::faceOf(false, true).ground, juce::Colour(0xff26282c));
    EXPECT_EQ(listrow::faceOf(false, true).ink, palette::text);
}

TEST(ListRow, HoverAddsNothingToASelectedRow)
{
    EXPECT_EQ(listrow::faceOf(true, true).ground, listrow::faceOf(true).ground);
    EXPECT_EQ(listrow::faceOf(true, true).ink, listrow::faceOf(true).ink);
}

TEST(ListRow, TheOddRowsShadeStaysBelowHover)
{
    const auto odd = listrow::faceOf(false, false, true, true);
    EXPECT_GT(sum(odd.ground), sum(palette::well));
    EXPECT_LT(sum(odd.ground), sum(listrow::faceOf(false, true).ground));
    EXPECT_EQ(listrow::faceOf(false, true, true, true).ground, listrow::faceOf(false, true).ground);
    EXPECT_EQ(listrow::faceOf(true, false, true, true).ground, listrow::faceOf(true).ground);
}

TEST(ListRow, ADisabledRowIsFaintAndDoesNotAnswerTheMouse)
{
    const auto face = listrow::faceOf(false, true, false);
    EXPECT_EQ(face.ground, palette::well);
    EXPECT_EQ(face.ink, palette::text.withAlpha(0.45f));
    EXPECT_EQ(listrow::faceOf(true, false, false).ground, listrow::faceOf(true).ground) << "it can still be the chosen one";
}

TEST(RowHover, ARowReachesFromItsFirstToItsLastPixel)
{
    HoveredList h;
    EXPECT_EQ(h.hover.row(), RowHover::none);
    EXPECT_EQ(h.at(headerHeight), 0);
    EXPECT_EQ(h.at(headerHeight + rowHeight - 1), 0);
    EXPECT_EQ(h.at(headerHeight + rowHeight), 1);
}

TEST(RowHover, TheHeaderIsNoRowAlsoAfterAScroll)
{
    HoveredList h;
    EXPECT_EQ(h.at(headerHeight - 1), RowHover::none);
    h.list.getViewport()->setViewPosition(0, 3 * rowHeight);
    EXPECT_EQ(h.at(headerHeight - 1), RowHover::none);
    EXPECT_EQ(h.at(headerHeight), 3);
}

TEST(RowHover, BelowTheLastRowIsNone)
{
    HoveredList h;
    h.list.setSize(100, headerHeight + 30 * rowHeight);
    EXPECT_EQ(h.at(headerHeight + 20 * rowHeight - 1), 19);
    EXPECT_EQ(h.at(headerHeight + 20 * rowHeight), RowHover::none);
}

TEST(RowHover, OnlyTheRowLeftAndTheRowEnteredArePainted)
{
    juce::Component page;
    page.setSize(100, 100);
    std::vector<int> painted;
    RowHover hover(page, [](juce::Point<int> at) { return at.y / 10; }, [&](int row) { painted.push_back(row); });
    hover.moveTo({5, 12});
    hover.moveTo({50, 18});
    EXPECT_EQ(painted, (std::vector<int>{1})) << "a move inside the row paints nothing";
    hover.moveTo({5, 25});
    EXPECT_EQ(painted, (std::vector<int>{1, 1, 2}));
    hover.leave();
    EXPECT_EQ(painted, (std::vector<int>{1, 1, 2, 2}));
    EXPECT_FALSE(hover.isOn(RowHover::none));
}

// Through the listener: the mouse over a child of the list counts, and leaving the list ends it.
TEST(RowHover, FollowsTheMouseOverTheListsChildren)
{
    HoveredList h;
    auto* rows = h.list.getViewport()->getViewedComponent();
    ASSERT_NE(rows, nullptr);
    const juce::Point<float> at(4.0f, 2.5f * rowHeight);
    const auto now = juce::Time::getCurrentTime();
    const juce::MouseEvent event(juce::Desktop::getInstance().getMainMouseSource(), at, {},
                                 juce::MouseInputSource::defaultPressure, 0.0f, 0.0f, 0.0f, 0.0f, rows, rows, now, at, now, 0,
                                 false);
    auto& listener = static_cast<juce::MouseListener&>(h.hover);
    listener.mouseMove(event);
    EXPECT_EQ(h.hover.row(), 2);
    listener.mouseExit(event);
    EXPECT_EQ(h.hover.row(), RowHover::none);
}

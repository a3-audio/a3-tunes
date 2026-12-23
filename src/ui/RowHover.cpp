// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "RowHover.h"

namespace
{
// The part of a list its rows are seen in: not its header, not its scrollbar.
bool showsRowsAt(const juce::Viewport& viewport, juce::Point<int> at)
{
    return viewport.getBounds().withSize(viewport.getViewWidth(), viewport.getViewHeight()).contains(at);
}

int rowOf(const juce::ListBox& list, juce::Point<int> at)
{
    return showsRowsAt(*list.getViewport(), at) ? list.getRowContainingPosition(at.x, at.y) : RowHover::none;
}

int rowOf(const juce::TreeView& tree, juce::Point<int> at)
{
    if (!showsRowsAt(*tree.getViewport(), at))
        return RowHover::none;
    const auto* item = tree.getItemAt(at.y);
    return item != nullptr ? item->getRowNumberInTree() : RowHover::none;
}

void repaintItem(const juce::TreeView& tree, int row)
{
    if (const auto* item = tree.getItemOnRow(row))
        item->repaintItem();
}
} // namespace

RowHover::RowHover(juce::Component& listToFollow, RowAt at, RepaintRow repaint)
    : list(listToFollow), rowAt(std::move(at)), repaintRow(std::move(repaint))
{
    list.addMouseListener(this, true);
}

RowHover::RowHover(juce::ListBox& box)
    : RowHover(box, [&box](juce::Point<int> at) { return rowOf(box, at); }, [&box](int row) { box.repaintRow(row); })
{
}

RowHover::RowHover(juce::TreeView& tree)
    : RowHover(tree, [&tree](juce::Point<int> at) { return rowOf(tree, at); }, [&tree](int row) { repaintItem(tree, row); })
{
}

RowHover::~RowHover()
{
    list.removeMouseListener(this);
}

void RowHover::moveTo(juce::Point<int> at)
{
    set(rowAt(at));
}

void RowHover::leave()
{
    set(none);
}

void RowHover::set(int row)
{
    if (row == hovered)
        return;
    const auto left = std::exchange(hovered, row);
    for (const auto changed : {left, hovered})
        if (changed != none)
            repaintRow(changed);
}

// A finger is on no row once it is lifted: only what can hover does.
void RowHover::follow(const juce::MouseEvent& event)
{
    if (!event.source.canHover())
        return leave();
    moveTo(event.getEventRelativeTo(&list).getPosition());
}

void RowHover::mouseEnter(const juce::MouseEvent& event)
{
    follow(event);
}

void RowHover::mouseMove(const juce::MouseEvent& event)
{
    follow(event);
}

// The next row's enter follows when the mouse only went from one row to another.
void RowHover::mouseExit(const juce::MouseEvent&)
{
    leave();
}

void RowHover::mouseUp(const juce::MouseEvent& event)
{
    follow(event);
}

void RowHover::mouseWheelMove(const juce::MouseEvent& event, const juce::MouseWheelDetails&)
{
    follow(event);
}

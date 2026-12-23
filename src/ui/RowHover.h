// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
// Which row of a list the mouse is on: JUCE does not tell a list's row painters. It listens to the list and
// everything in it, and has only the row left and the row entered painted again.
#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

#include <functional>
#include <utility>

class RowHover : public juce::MouseListener
{
public:
    static constexpr int none = -1;
    using RowAt = std::function<int(juce::Point<int>)>;
    using RepaintRow = std::function<void(int row)>;

    // `list` outlives this. `rowAt` takes a point of the list and answers the row there, or none.
    RowHover(juce::Component& list, RowAt rowAt, RepaintRow repaintRow);
    explicit RowHover(juce::ListBox&);
    // A tree's rows by their number (TreeViewItem::getRowNumberInTree): an item may be made again under the mouse.
    explicit RowHover(juce::TreeView&);
    ~RowHover() override;

    int row() const { return hovered; }
    bool isOn(int row) const { return row != none && row == hovered; }
    // What the mouse does, callable from a test: it is at a point of the list, or gone.
    void moveTo(juce::Point<int>);
    void leave();

private:
    void mouseEnter(const juce::MouseEvent&) override;
    void mouseMove(const juce::MouseEvent&) override;
    void mouseExit(const juce::MouseEvent&) override;
    void mouseUp(const juce::MouseEvent&) override;
    void mouseWheelMove(const juce::MouseEvent&, const juce::MouseWheelDetails&) override;
    void follow(const juce::MouseEvent&);
    void set(int row);

    juce::Component& list;
    RowAt rowAt;
    RepaintRow repaintRow;
    int hovered = none;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(RowHover)
};

// The one of `rows` that holds `at`, for a page that lays out and paints its rows itself.
template <typename Rows>
int rowHolding(const Rows& rows, juce::Point<int> at)
{
    for (size_t row = 0; row < rows.size(); ++row)
        if (rows[row].contains(at))
            return (int)row;
    return RowHover::none;
}

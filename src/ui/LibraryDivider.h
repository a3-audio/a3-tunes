// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

#include <functional>

// The divider between the PLAY page's decks and its library (mockup play-mirrored, 2026-12-09): the gap
// between them, a grip in its middle. Dragged up or down it says where its top should be now (in its
// parent's coordinates); the window turns that into the decks' share (dualview::deckShareFor) and lays the
// page out again. A double click asks for the first share back. The grip's size is a share of the divider's.
class LibraryDivider : public juce::Component, public juce::SettableTooltipClient
{
public:
    LibraryDivider();

    // A drag moved the divider: its top, in the parent's coordinates.
    std::function<void(int top)> onDrag;
    // A double click: back to where it starts.
    std::function<void()> onReset;

    juce::Rectangle<int> gripArea() const;
    // The distance between two dots' centres (a dot is the grip's height, the gap between two dots one more).
    int dotPitch() const;

    void paint(juce::Graphics&) override;
    void mouseDown(const juce::MouseEvent&) override;
    void mouseDrag(const juce::MouseEvent&) override;
    void mouseDoubleClick(const juce::MouseEvent&) override;

private:
    int grabbedAt = 0; // where in the divider the press was
};

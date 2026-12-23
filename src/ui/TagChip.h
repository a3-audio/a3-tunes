// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "KeyFace.h"

#include <juce_gui_basics/juce_gui_basics.h>

#include <vector>

// One tag as the TAGS page and the library's tag filter draw it (mockup tunes-tags-2026-12-17): a rounded key in the
// key colour, lit when the tag is on (neutral, palette::lit); a count after the name (the filter's: the rows a tap
// would leave); dimmed (still tappable) when that count is 0. An "add" chip (+ tag, + GROUP) and a suggestion have a
// dashed outline and no fill. Every size is a share of the chip's height.
class TagChip : public juce::Button
{
public:
    enum class Kind
    {
        tag,
        add,
        suggestion
    };

    explicit TagChip(const juce::String& name, Kind = Kind::tag);

    Kind kind() const { return chipKind; }
    void setOn(bool);
    bool isOn() const { return on; }
    // -1: no count shown.
    void setCount(int);
    int count() const { return shownCount; }
    void setDimmed(bool);
    bool isDimmed() const { return dimmed; }

    // The width the name (and count) want at `height`.
    int idealWidth(int height) const;

    void paintButton(juce::Graphics&, bool highlighted, bool down) override;

private:
    keyface::State stateFor(bool highlighted, bool down) const;
    void paintDashes(juce::Graphics&) const;

    Kind chipKind;
    bool on = false, dimmed = false;
    int shownCount = -1;
};

namespace tagchips
{
// Chips of `widths` in rows `height` high left to right, wrapping, `gap` apart; a chip wider than the area takes the
// area's width. One that falls below `area` gets an empty rectangle (not shown).
std::vector<juce::Rectangle<int>> flow(const std::vector<int>& widths, juce::Rectangle<int> area, int height, int gap);
// The height `flow` needs for these chips in `width`.
int flowHeight(const std::vector<int>& widths, int width, int height, int gap);
// A group's small colour dot (the only place a group's colour shows): `colour` an index into palette::tagGroup
// (tags::shownColour); none for tags::noColour.
void paintGroupDot(juce::Graphics&, juce::Rectangle<float> box, int colour);
} // namespace tagchips

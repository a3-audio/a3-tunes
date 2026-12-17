// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "TagChip.h"
#include "Tags.h"

#include <juce_gui_basics/juce_gui_basics.h>

#include <functional>
#include <memory>
#include <vector>

// The library's TAGS page, its left part (mockup tunes-tags-2026-12-17, 2 and 2b): every group (the vocabulary's,
// then "My tags") with its colour dot, its name and "any of", its chips under it. A chip carries the number of
// tracks a tap on it would leave and is dimmed at 0, still tappable. The groups stand in as many columns as the
// width holds, stacked within a column. A tap asks the owner (onToggle); the owner shows the filter again (show).
class TagFilterPanel : public juce::Component
{
public:
    TagFilterPanel() = default;

    void setLineHeight(int);
    void setGroups(const std::vector<tags::Group>&);
    // Lit chips, counts and dimming for `filter` over the library's tracks (each track's myTags).
    void show(const tags::Filter&, const std::vector<juce::StringArray>& library);

    std::function<void(const juce::String& tag)> onToggle;

    // The chip of `tag`, null when no group has it.
    TagChip* chip(const juce::String& tag);
    int chipCount() const { return (int)chips.size(); }
    // The height every chip needs at `width` (the library's scroller sizes the panel to it).
    int naturalHeight(int width) const;
    // Where group `index`'s head (dot and name) is drawn.
    juce::Rectangle<int> headArea(int group) const;

    void paint(juce::Graphics&) override;
    void resized() override;

private:
    int place(juce::Rectangle<int> area, bool apply);

    struct Placed
    {
        int group;
        std::unique_ptr<TagChip> chip;
    };

    std::vector<tags::Group> groups;
    std::vector<Placed> chips;
    std::vector<juce::Rectangle<int>> heads;
    juce::Rectangle<int> footer;
    int line = 24;
};

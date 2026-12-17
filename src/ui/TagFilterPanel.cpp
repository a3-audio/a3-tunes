// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "TagFilterPanel.h"

#include "Palette.h"

#include <algorithm>

namespace
{
// Shares of the window's line.
constexpr float chipLines = 1.45f;     // a chip's height
constexpr float gapLines = 0.3f;       // between chips, and around the panel
constexpr float headLines = 1.05f;     // a group's head
constexpr float headTextLines = 0.62f; // its text
constexpr float dotLines = 0.3f;       // its colour dot
constexpr float columnLines = 15.0f;   // the narrowest column
constexpr float footerLines = 1.0f;    // the rule line at the bottom
constexpr float footerTextLines = 0.55f;
} // namespace

void TagFilterPanel::setLineHeight(int newLine)
{
    if (newLine == line || newLine <= 0)
        return;
    line = newLine;
    resized();
}

void TagFilterPanel::setGroups(const std::vector<tags::Group>& newGroups)
{
    groups = newGroups;
    chips.clear();
    for (size_t g = 0; g < groups.size(); ++g)
        for (const auto& tag : groups[g].tags)
        {
            auto chip = std::make_unique<TagChip>(tag);
            chip->setTooltip("Tap to show tracks tagged " + tag + "; again to leave it out");
            chip->onClick = [this, tag] {
                if (onToggle)
                    onToggle(tag);
            };
            addAndMakeVisible(*chip);
            chips.push_back({(int)g, std::move(chip)});
        }
    resized();
    repaint();
}

void TagFilterPanel::show(const tags::Filter& filter, const std::vector<juce::StringArray>& library)
{
    for (auto& placed : chips)
    {
        const auto tag = placed.chip->getButtonText();
        const auto left = filter.countIfToggled(tag, library, groups);
        placed.chip->setOn(filter.isOn(tag));
        placed.chip->setCount(left);
        placed.chip->setDimmed(left == 0);
    }
    resized(); // a count's width changes a chip's
}

TagChip* TagFilterPanel::chip(const juce::String& tag)
{
    for (auto& placed : chips)
        if (placed.chip->getButtonText().equalsIgnoreCase(tag))
            return placed.chip.get();
    return nullptr;
}

juce::Rectangle<int> TagFilterPanel::headArea(int group) const
{
    return group >= 0 && group < (int)heads.size() ? heads[(size_t)group] : juce::Rectangle<int>();
}

void TagFilterPanel::resized()
{
    const auto gap = juce::roundToInt((float)line * gapLines);
    auto area = getLocalBounds().reduced(gap);
    footer = area.removeFromBottom(juce::roundToInt((float)line * footerLines));
    heads.assign(groups.size(), {});
    place(area, true);
}

// Review M5: the panel is as tall as its chips need (the library scrolls it), so no chip is ever left out.
int TagFilterPanel::naturalHeight(int width) const
{
    const auto gap = juce::roundToInt((float)line * gapLines);
    const auto area = juce::Rectangle<int>(0, 0, width, 1 << 20).reduced(gap);
    return const_cast<TagFilterPanel*>(this)->place(area, false) + juce::roundToInt((float)line * footerLines) + gap;
}

// The groups in columns, stacked within a column; the lowest bottom. `apply`: the chips and heads take their places.
int TagFilterPanel::place(juce::Rectangle<int> area, bool apply)
{
    const auto gap = juce::roundToInt((float)line * gapLines);
    const auto chipHeight = juce::roundToInt((float)line * chipLines);
    const auto headHeight = juce::roundToInt((float)line * headLines);
    if (groups.empty() || area.isEmpty())
        return area.getY();

    const auto columns = std::clamp(area.getWidth() / std::max(1, juce::roundToInt((float)line * columnLines)), 1,
                                    (int)groups.size());
    const auto columnWidth = (area.getWidth() - gap * (columns - 1)) / columns;
    std::vector<int> tops((size_t)columns, area.getY());
    for (size_t g = 0; g < groups.size(); ++g)
    {
        const auto column = (int)g % columns;
        const auto x = area.getX() + column * (columnWidth + gap);
        auto& top = tops[(size_t)column];
        if (apply)
            heads[g] = {x, top, columnWidth, headHeight};
        top += headHeight;

        std::vector<TagChip*> own;
        std::vector<int> widths;
        for (auto& placed : chips)
            if (placed.group == (int)g)
            {
                own.push_back(placed.chip.get());
                widths.push_back(placed.chip->idealWidth(chipHeight));
            }
        if (apply)
        {
            const auto spot = juce::Rectangle<int>(x, top, columnWidth, std::max(0, area.getBottom() - top));
            const auto placed = tagchips::flow(widths, spot, chipHeight, gap);
            for (size_t i = 0; i < own.size(); ++i)
            {
                own[i]->setBounds(placed[i]);
                own[i]->setVisible(!placed[i].isEmpty());
            }
        }
        top += tagchips::flowHeight(widths, columnWidth, chipHeight, gap) + gap;
    }
    return *std::max_element(tops.begin(), tops.end());
}

void TagFilterPanel::paint(juce::Graphics& g)
{
    g.fillAll(palette::panel);
    const auto dot = (float)line * dotLines;
    for (size_t i = 0; i < groups.size() && i < heads.size(); ++i)
    {
        auto head = heads[i];
        if (head.isEmpty())
            continue;
        tagchips::paintGroupDot(g, head.removeFromLeft(juce::roundToInt(dot * 2.2f)).toFloat().withSizeKeepingCentre(dot, dot),
                                tags::shownColour(groups[i], (int)i));
        const juce::Font name(juce::FontOptions((float)line * headTextLines, juce::Font::bold));
        const auto title = groups[i].name.toUpperCase();
        g.setFont(name);
        g.setColour(palette::textDim);
        // A little more than the text: drawText leaves out a glyph that does not fit whole.
        const auto width = juce::roundToInt(juce::GlyphArrangement::getStringWidth(name, title) + (float)line * 0.5f);
        g.drawText(title, head.removeFromLeft(width), juce::Justification::centredLeft, false);
        g.setFont(juce::FontOptions((float)line * footerTextLines));
        g.drawText("  any of", head, juce::Justification::centredLeft, false);
    }
    g.setColour(palette::textDim);
    g.setFont(juce::FontOptions((float)line * footerTextLines));
    g.drawText(juce::String(juce::CharPointer_UTF8(
                   "within a group: any of  \xc2\xb7  between groups: all of  \xc2\xb7  counts show what each tap would leave")),
               footer, juce::Justification::centredLeft, true);
}

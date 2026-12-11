// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "ZoneChapter.h"

#include "Palette.h"

#include <cmath>

namespace
{
constexpr int defaultId = 1; // the layout box's first item; layout i is i + 2
constexpr float fieldInsetPerRow = 0.0625f;
} // namespace

ZoneChapter::ZoneChapter(const juce::String& headingText, float captionShare) : captionShare(captionShare)
{
    heading.setText(headingText, juce::dontSendNotification);
    heading.setColour(juce::Label::textColourId, palette::text);
    heading.setFont(juce::FontOptions().withStyle("Bold"));
    for (auto* caption : {&layoutCaption, &crossoverCaption, &crossoverNote})
        caption->setColour(juce::Label::textColourId, palette::textDim);
    onToggle.setColour(juce::ToggleButton::textColourId, palette::text);
    onToggle.setTooltip(headingText + " plays on its ports; off: no ports, the zone is silent");
    subToggle.setColour(juce::ToggleButton::textColourId, palette::text);
    subToggle.setTooltip("The layout's sub plays on its own port; off: no sub port, the tops play full range");
    layoutBox.setTooltip("The speaker layout " + headingText + " is decoded for; Default: the one shipped with A3 Core");
    crossover.setRange(lowestCrossoverHz, highestCrossoverHz, 1.0);
    crossover.setTextValueSuffix(" Hz");
    crossover.setTooltip("Where the sub takes over from the tops (IEM's low and high pass); double click: the "
                         "layout's own");
    crossover.setLookAndFeel(&knobLook);
    crossover.setColour(juce::Slider::rotarySliderFillColourId, palette::selected);
    crossover.setColour(juce::Slider::textBoxTextColourId, palette::text);
    crossover.setColour(juce::Slider::textBoxOutlineColourId, palette::outline);

    layoutBox.onChange = [this] { chooseLayout(layoutBox.getSelectedId() - defaultId); };
    onToggle.onClick = [this] { chooseOn(onToggle.getToggleState()); };
    subToggle.onClick = [this] { chooseSub(subToggle.getToggleState()); };
    crossover.onDragEnd = [this] { chooseCrossover((float)crossover.getValue()); };
    crossover.onValueChange = [this] {
        if (!crossover.isMouseButtonDown())
            chooseCrossover((float)crossover.getValue());
    };
    for (auto* child : std::initializer_list<juce::Component*>{&heading, &onToggle, &layoutCaption, &layoutBox, &subToggle,
                                                               &crossoverCaption, &crossover, &crossoverNote})
        addAndMakeVisible(child);
}

ZoneChapter::~ZoneChapter()
{
    crossover.setLookAndFeel(nullptr);
}

void ZoneChapter::show(const Shown& shown)
{
    layouts = shown.layouts;
    onToggle.setToggleState(shown.chosen.on, juce::dontSendNotification);
    onToggle.setEnabled(shown.available);
    layoutBox.clear(juce::dontSendNotification);
    layoutBox.addItem(shown.defaultName.isEmpty() ? juce::String("Default (none)") : "Default (" + shown.defaultName + ")",
                      defaultId);
    int selected = defaultId;
    for (size_t i = 0; i < layouts.size(); ++i)
    {
        const auto id = (int)i + defaultId + 1;
        layoutBox.addItem(layouts[i].describe(), id);
        if (layouts[i].directory == shown.chosen.layout)
            selected = id;
    }
    layoutBox.setSelectedId(selected, juce::dontSendNotification);
    layoutBox.setEnabled(shown.available);

    const bool layoutHasSub = shown.facts.has_value() && shown.facts->hasSub;
    subToggle.setToggleState(layoutHasSub && shown.chosen.sub, juce::dontSendNotification);
    subToggle.setEnabled(shown.available && layoutHasSub);

    layoutsOwnHz = shown.facts.has_value() ? shown.facts->crossoverHz : 0.0f;
    const auto value = shown.chosen.crossoverHz > 0.0f ? shown.chosen.crossoverHz : layoutsOwnHz;
    crossover.setDoubleClickReturnValue(layoutsOwnHz > 0.0f, juce::jlimit((double)lowestCrossoverHz,
                                                                          (double)highestCrossoverHz, (double)layoutsOwnHz));
    crossover.setValue(juce::jlimit((float)lowestCrossoverHz, (float)highestCrossoverHz, value), juce::dontSendNotification);
    crossover.setEnabled(shown.available && layoutHasSub && shown.chosen.sub);
    crossoverNote.setText(crossoverIsTheLayouts() ? "the layout's own" : "", juce::dontSendNotification);
}

void ZoneChapter::chooseLayout(int index)
{
    if (!juce::isPositiveAndNotGreaterThan(index, (int)layouts.size()) || onLayout == nullptr)
        return;
    onLayout(index == 0 ? juce::File() : layouts[(size_t)index - 1].directory);
}

void ZoneChapter::chooseOn(bool on)
{
    if (onOn != nullptr)
        onOn(on);
}

void ZoneChapter::chooseSub(bool on)
{
    if (onSub != nullptr)
        onSub(on);
}

void ZoneChapter::chooseCrossover(float hz)
{
    const auto kept = juce::jlimit((float)lowestCrossoverHz, (float)highestCrossoverHz, std::round(hz));
    if (onCrossover != nullptr)
        onCrossover(kept == layoutsOwnHz ? 0.0f : kept);
}

juce::StringArray ZoneChapter::layoutChoices() const
{
    juce::StringArray choices;
    for (int i = 0; i < layoutBox.getNumItems(); ++i)
        choices.add(layoutBox.getItemText(i));
    return choices;
}

int ZoneChapter::shownLayout() const
{
    return layoutBox.getSelectedId() - defaultId;
}

bool ZoneChapter::layoutSelectable() const
{
    return layoutBox.isEnabled();
}

bool ZoneChapter::subShown() const
{
    return subToggle.getToggleState();
}

bool ZoneChapter::subSelectable() const
{
    return subToggle.isEnabled();
}

float ZoneChapter::crossoverShown() const
{
    return (float)crossover.getValue();
}

bool ZoneChapter::crossoverIsTheLayouts() const
{
    return layoutsOwnHz > 0.0f && (float)crossover.getValue() == layoutsOwnHz;
}

bool ZoneChapter::crossoverSelectable() const
{
    return crossover.isEnabled();
}

// Four rows of equal height: the heading, the layout, Subwoofer, Crossover (the pot a row high, its value
// beside it, then whether it is the layout's own).
void ZoneChapter::resized()
{
    auto area = getLocalBounds();
    const auto row = area.getHeight() / rows;
    const auto inset = (int)((float)row * fieldInsetPerRow);
    const auto captionWidth = juce::roundToInt((float)area.getWidth() * captionShare);
    auto headingRow = area.removeFromTop(row);
    heading.setBounds(headingRow.removeFromLeft(captionWidth));
    onToggle.setBounds(headingRow);
    auto layoutRow = area.removeFromTop(row);
    layoutCaption.setBounds(layoutRow.removeFromLeft(captionWidth));
    layoutBox.setBounds(layoutRow.reduced(0, inset));
    auto subRow = area.removeFromTop(row);
    subRow.removeFromLeft(captionWidth);
    subToggle.setBounds(subRow);
    auto crossoverRow = area.removeFromTop(row);
    crossoverCaption.setBounds(crossoverRow.removeFromLeft(captionWidth));
    crossover.setTextBoxStyle(juce::Slider::TextBoxRight, false, row * 3, row - 2 * inset);
    crossover.setBounds(crossoverRow.removeFromLeft(row * 4));
    crossoverNote.setBounds(crossoverRow);
}

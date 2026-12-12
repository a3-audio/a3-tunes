// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "TrackPageBar.h"

#include "Palette.h"

#include <algorithm>

namespace
{
// The mockup's bar: 50 units high at a 26 unit line; the rest are shares of that height.
constexpr float barLines = 1.9f;
constexpr float padShare = 0.2f, gapShare = 0.12f;     // 10 and 6 units
constexpr float keyWidthShare = 1.4f, keyHeightShare = 0.76f;
constexpr float labelWidthShare = 0.3f;                // a section's upward name
constexpr float separatorMarginShare = 0.16f;          // either side of the line between sections
constexpr float separatorHeightShare = 0.6f;
constexpr float titleFontShare = 0.36f, labelFontShare = 0.2f;
constexpr float labelHeightShare = 0.9f;               // a section's name runs up this much of the bar
constexpr float cornerShare = 0.1f;

void styleKey(juce::TextButton& key)
{
    key.setColour(juce::TextButton::buttonColourId, palette::key);
    key.setColour(juce::TextButton::buttonOnColourId, palette::selected);
    key.setColour(juce::TextButton::textColourOffId, palette::text);
    key.setColour(juce::TextButton::textColourOnId, palette::background);
    key.setColour(juce::ComboBox::outlineColourId, palette::outline);
}
} // namespace

int TrackPageBar::heightFor(int lineHeight)
{
    return juce::roundToInt((float)lineHeight * barLines);
}

void TrackPageBar::setTitle(const juce::String& text)
{
    if (text == titleText)
        return;
    titleText = text;
    repaint(titleArea);
}

void TrackPageBar::addSection(const juce::String& name)
{
    sections.push_back({name, {}, {}, -1});
}

juce::TextButton& TrackPageBar::addKey(const juce::String& text, const juce::String& tip, float widthInKeys)
{
    auto key = std::make_unique<juce::TextButton>(text);
    key->setTooltip(tip);
    styleKey(*key);
    auto& added = *key;
    keys.push_back(std::move(key));
    addControl(added, widthInKeys);
    return added;
}

void TrackPageBar::addControl(juce::Component& control, float widthInKeys)
{
    if (sections.empty())
        addSection({});
    sections.back().items.push_back({&control, widthInKeys});
    addAndMakeVisible(control);
}

void TrackPageBar::setLit(juce::TextButton& key, bool lit)
{
    key.setToggleState(lit, juce::dontSendNotification);
}

juce::Rectangle<int> TrackPageBar::sectionLabelArea(int index) const
{
    return index >= 0 && index < (int)sections.size() ? sections[(size_t)index].label : juce::Rectangle<int>();
}

void TrackPageBar::paint(juce::Graphics& g)
{
    const auto height = (float)getHeight();
    const auto box = getLocalBounds().toFloat().reduced(0.5f);
    g.setColour(palette::panel);
    g.fillRoundedRectangle(box, height * cornerShare);
    g.setColour(palette::outline);
    g.drawRoundedRectangle(box, height * cornerShare, 1.0f);

    g.setColour(palette::text);
    g.setFont(juce::FontOptions(height * titleFontShare, juce::Font::bold));
    g.drawText(titleText, titleArea, juce::Justification::centredLeft, true);

    const auto separatorHeight = height * separatorHeightShare;
    for (const auto& section : sections)
    {
        if (section.separatorX >= 0)
        {
            g.setColour(palette::outline);
            g.fillRect((float)section.separatorX, (height - separatorHeight) * 0.5f, 1.0f, separatorHeight);
        }
        if (section.name.isEmpty() || section.label.isEmpty())
            continue;
        // Written upwards, as the mockup's vertical section names.
        juce::Graphics::ScopedSaveState state(g);
        const auto area = section.label.toFloat();
        g.addTransform(juce::AffineTransform::rotation(-juce::MathConstants<float>::halfPi, area.getCentreX(),
                                                       area.getCentreY()));
        g.setColour(palette::textDim);
        g.setFont(juce::FontOptions(height * labelFontShare, juce::Font::bold));
        g.drawText(section.name, area.withSizeKeepingCentre(area.getHeight(), area.getWidth()),
                   juce::Justification::centred, false);
    }
}

void TrackPageBar::resized()
{
    const auto height = (float)getHeight();
    const auto gap = juce::roundToInt(height * gapShare);
    const auto labelWidth = juce::roundToInt(height * labelWidthShare);
    const auto margin = juce::roundToInt(height * separatorMarginShare);
    auto area = getLocalBounds().reduced(juce::roundToInt(height * padShare), 0);

    // What the sections need beside their keys: labels, gaps, the lines between them.
    float keyUnits = 0.0f;
    int fixed = 0;
    for (size_t s = 0; s < sections.size(); ++s)
    {
        const auto& section = sections[s];
        fixed += (s > 0 ? 2 * margin + 1 : 0) + (section.name.isEmpty() ? 0 : labelWidth + gap);
        fixed += gap * std::max(0, (int)section.items.size() - 1);
        for (const auto& item : section.items)
            keyUnits += item.widthInKeys;
    }
    const auto wanted = height * keyWidthShare * keyUnits;
    // The title keeps at least a share of the bar; the keys take what they need of the rest, packed right.
    const auto room = (float)std::max(0, area.getWidth() - fixed - gap - juce::roundToInt(height * keyWidthShare * 2.0f));
    const auto fit = wanted > 0.0f ? std::min(1.0f, room / wanted) : 1.0f;
    const auto keysWidth = juce::roundToInt(wanted * fit) + fixed;
    titleArea = area.removeFromLeft(std::max(0, area.getWidth() - keysWidth - gap));
    area.removeFromLeft(gap);

    const auto keyHeight = juce::roundToInt(height * keyHeightShare);
    for (size_t s = 0; s < sections.size(); ++s)
    {
        auto& section = sections[s];
        section.separatorX = -1;
        if (s > 0)
        {
            area.removeFromLeft(margin);
            section.separatorX = area.getX();
            area.removeFromLeft(margin + 1);
        }
        section.label = {};
        if (section.name.isNotEmpty())
        {
            section.label = area.removeFromLeft(labelWidth)
                                .withSizeKeepingCentre(labelWidth, juce::roundToInt(height * labelHeightShare));
            area.removeFromLeft(gap);
        }
        for (size_t i = 0; i < section.items.size(); ++i)
        {
            const auto& item = section.items[i];
            const auto width = juce::roundToInt(height * keyWidthShare * item.widthInKeys * fit);
            item.component->setBounds(area.removeFromLeft(width).withSizeKeepingCentre(width, keyHeight));
            if (i + 1 < section.items.size())
                area.removeFromLeft(gap);
        }
    }
}

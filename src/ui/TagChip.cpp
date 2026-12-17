// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "TagChip.h"

#include "Palette.h"

#include <algorithm>
#include <limits>

namespace
{
// Shares of the chip's height (the mockup's 60 unit chip: 20 text, 23 padding, 8 corner).
constexpr float textShare = 0.36f;
constexpr float countShare = 0.26f;
constexpr float paddingShare = 0.38f;
constexpr float countGapShare = 0.18f;
constexpr float cornerShare = 0.13f;
constexpr float dashShare = 0.1f;
constexpr float dimAlpha = 0.45f;
constexpr float countAlpha = 0.75f;

juce::Font nameFont(int height, bool bold)
{
    return juce::Font(juce::FontOptions((float)height * textShare, bold ? juce::Font::bold : juce::Font::plain));
}

juce::Font countFont(int height)
{
    return juce::Font(juce::FontOptions((float)height * countShare));
}

int textWidth(const juce::Font& font, const juce::String& text)
{
    return juce::roundToInt(juce::GlyphArrangement::getStringWidth(font, text));
}
} // namespace

TagChip::TagChip(const juce::String& name, Kind kind) : juce::Button(name), chipKind(kind)
{
    setWantsKeyboardFocus(false);
}

void TagChip::setOn(bool shouldBeOn)
{
    if (on == shouldBeOn)
        return;
    on = shouldBeOn;
    repaint();
}

void TagChip::setCount(int newCount)
{
    if (shownCount == newCount)
        return;
    shownCount = newCount;
    repaint();
}

void TagChip::setDimmed(bool shouldBeDimmed)
{
    if (dimmed == shouldBeDimmed)
        return;
    dimmed = shouldBeDimmed;
    repaint();
}

int TagChip::idealWidth(int height) const
{
    auto width = textWidth(nameFont(height, true), getButtonText());
    if (shownCount >= 0)
        width += juce::roundToInt((float)height * countGapShare) + textWidth(countFont(height), juce::String(shownCount));
    return width + 2 * juce::roundToInt((float)height * paddingShare);
}

void TagChip::paintButton(juce::Graphics& g, bool highlighted, bool down)
{
    const auto height = getHeight();
    const auto box = getLocalBounds().toFloat().reduced(0.5f);
    const auto corner = (float)height * cornerShare;
    if (chipKind == Kind::tag)
    {
        g.setColour(on ? palette::selected : palette::key.brighter(highlighted || down ? 0.15f : 0.0f));
        g.fillRoundedRectangle(box, corner);
        g.setColour(palette::outline);
        g.drawRoundedRectangle(box, corner, 1.0f);
    }
    else
    {
        juce::Path outline;
        outline.addRoundedRectangle(box, corner);
        const float dash[] = {(float)height * dashShare, (float)height * dashShare * 0.6f};
        juce::Path dashed;
        juce::PathStrokeType(1.0f).createDashedStroke(dashed, outline, dash, 2);
        g.setColour(chipKind == Kind::suggestion ? palette::selected.withAlpha(0.6f) : palette::outline.brighter(0.3f));
        g.fillPath(dashed);
    }

    auto textColour = on ? palette::background : (chipKind == Kind::tag ? palette::text : palette::textDim);
    if (dimmed && !on)
        textColour = textColour.withAlpha(dimAlpha);
    auto area = getLocalBounds().reduced(juce::roundToInt((float)height * paddingShare), 0);
    if (shownCount >= 0)
    {
        const auto countText = juce::String(shownCount);
        g.setFont(countFont(height));
        g.setColour(textColour.withMultipliedAlpha(countAlpha));
        const auto countArea = area.removeFromRight(textWidth(countFont(height), countText));
        g.drawText(countText, countArea, juce::Justification::centredRight, false);
        area.removeFromRight(juce::roundToInt((float)height * countGapShare));
    }
    g.setFont(nameFont(height, on));
    g.setColour(textColour);
    g.drawFittedText(getButtonText(), area, juce::Justification::centredLeft, 1, 0.9f);
}

namespace tagchips
{
std::vector<juce::Rectangle<int>> flow(const std::vector<int>& widths, juce::Rectangle<int> area, int height, int gap)
{
    std::vector<juce::Rectangle<int>> out;
    int x = area.getX(), y = area.getY();
    for (const auto wanted : widths)
    {
        const auto width = std::min(wanted, area.getWidth());
        if (x > area.getX() && x + width > area.getRight())
        {
            x = area.getX();
            y += height + gap;
        }
        out.push_back(y + height <= area.getBottom() ? juce::Rectangle<int>(x, y, width, height) : juce::Rectangle<int>());
        x += width + gap;
    }
    return out;
}

int flowHeight(const std::vector<int>& widths, int width, int height, int gap)
{
    if (widths.empty())
        return 0;
    const auto placed = flow(widths, {0, 0, width, std::numeric_limits<int>::max() / 2}, height, gap);
    return placed.back().getBottom();
}

void paintGroupDot(juce::Graphics& g, juce::Rectangle<float> box, int colour)
{
    if (colour < 0)
        return; // the group has no colour: no dot
    const auto side = std::min(box.getWidth(), box.getHeight());
    g.setColour(palette::tagGroup(colour));
    g.fillEllipse(box.withSizeKeepingCentre(side, side));
}
} // namespace tagchips

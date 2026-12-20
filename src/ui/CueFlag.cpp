// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "CueFlag.h"

#include "ColourDifference.h"
#include "Palette.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <numeric>

namespace cueflag
{
namespace
{
constexpr float cornerShare = 0.15f;

float textWidth(const juce::String& text, float flagHeight)
{
    return juce::GlyphArrangement::getStringWidth(juce::Font(font(flagHeight)), text);
}

// The flag's width for its label alone.
float labelWidth(const juce::String& label, float flagHeight)
{
    return std::max(flagHeight * letterWidthShare, textWidth(label, flagHeight) + 2.0f * flagHeight * padShare);
}

int rowsIn(juce::Rectangle<float> band, float flagHeight)
{
    const auto fit = (int)std::floor(band.getHeight() / flagHeight + 1.0e-4f);
    return std::clamp(fit, 1, maxRows);
}

std::vector<size_t> inTimeOrder(const std::vector<Mark>& marks)
{
    std::vector<size_t> order(marks.size());
    std::iota(order.begin(), order.end(), size_t{0});
    std::stable_sort(order.begin(), order.end(), [&](size_t a, size_t b) { return marks[a].x < marks[b].x; });
    return order;
}

// Each named flag of a row whose room up to the next flag (or the band's end) holds its name grows to hold it.
void addNames(const std::vector<Mark>& marks, std::vector<Placed>& placed, juce::Rectangle<float> band, float flagHeight)
{
    const auto gap = flagHeight * gapShare;
    for (int row = 0; row < maxRows; ++row)
    {
        std::vector<size_t> inRow;
        for (size_t i = 0; i < placed.size(); ++i)
            if (placed[i].row == row)
                inRow.push_back(i);
        std::sort(inRow.begin(), inRow.end(), [&](size_t a, size_t b) { return placed[a].box.getX() < placed[b].box.getX(); });
        for (size_t k = 0; k < inRow.size(); ++k)
        {
            auto& flag = placed[inRow[k]];
            const auto& name = marks[inRow[k]].name;
            const auto hangsLeft = flag.box.getX() < flag.lineX - 0.01f;
            if (name.isEmpty() || hangsLeft)
                continue;
            const auto end = k + 1 < inRow.size() ? placed[inRow[k + 1]].box.getX() - gap : band.getRight();
            const auto wanted = textWidth(name, flagHeight) + flagHeight * padShare;
            if (flag.box.getRight() + wanted > end)
                continue;
            flag.box.setWidth(flag.box.getWidth() + wanted);
            flag.named = true;
        }
    }
}
} // namespace

Mark markOf(const StripFlag& flag, float x)
{
    return {x, flag.letter, flag.colour.value_or(palette::selected), flag.name};
}

std::vector<Placed> layout(const std::vector<Mark>& marks, juce::Rectangle<float> band, float flagHeight)
{
    std::vector<Placed> placed(marks.size());
    if (marks.empty() || flagHeight <= 0.0f)
        return placed;
    const auto rows = rowsIn(band, flagHeight);
    const auto gap = flagHeight * gapShare;
    std::vector<float> rowEnd((size_t)rows, -std::numeric_limits<float>::infinity());
    for (const auto i : inTimeOrder(marks))
    {
        const auto& mark = marks[i];
        const auto width = labelWidth(mark.label, flagHeight);
        auto left = mark.x + width > band.getRight() ? mark.x - width : mark.x;
        int row = -1;
        for (int r = 0; r < rows && row < 0; ++r)
            if (left >= rowEnd[(size_t)r] + gap)
                row = r;
        if (row < 0)
        {
            row = (int)std::distance(rowEnd.begin(), std::min_element(rowEnd.begin(), rowEnd.end()));
            left = rowEnd[(size_t)row] + gap;
        }
        placed[i] = {{left, band.getY() + (float)row * flagHeight, width, flagHeight}, mark.x, row, false};
        rowEnd[(size_t)row] = left + width;
    }
    addNames(marks, placed, band, flagHeight);
    return placed;
}

juce::Colour inkOn(juce::Colour fill)
{
    const auto dark = colourdiff::contrastRatio(fill.getARGB(), palette::background.getARGB());
    const auto light = colourdiff::contrastRatio(fill.getARGB(), palette::text.getARGB());
    return dark >= light ? palette::background : palette::text;
}

juce::FontOptions font(float flagHeight)
{
    return juce::FontOptions(flagHeight * fontShare, juce::Font::bold);
}

void paintLine(juce::Graphics& g, const Mark& mark, const Placed& placed, float lineTop, float lineBottom)
{
    const auto width = std::max(1.0f, placed.box.getHeight() * lineShare);
    g.setColour(mark.colour.withMultipliedAlpha(lineAlpha));
    g.fillRect(placed.lineX - width * 0.5f, lineTop, width, lineBottom - lineTop);
}

void paint(juce::Graphics& g, const Mark& mark, const Placed& placed, float lineTop, float lineBottom)
{
    paintLine(g, mark, placed, lineTop, lineBottom);
    paintFlag(g, mark, placed);
}

void paintAll(juce::Graphics& g, const std::vector<Mark>& marks, const std::vector<Placed>& placed, float lineTop,
              float lineBottom)
{
    const auto count = std::min(marks.size(), placed.size());
    for (size_t i = 0; i < count; ++i)
        paintLine(g, marks[i], placed[i], lineTop, lineBottom);
    for (size_t i = 0; i < count; ++i)
        paintFlag(g, marks[i], placed[i]);
}

void paintFlag(juce::Graphics& g, const Mark& mark, const Placed& placed)
{
    const auto height = placed.box.getHeight();
    g.setColour(mark.colour);
    g.fillRoundedRectangle(placed.box, height * cornerShare);
    g.setColour(inkOn(mark.colour));
    g.setFont(font(height));
    auto box = placed.box;
    const auto label = box.removeFromLeft(labelWidth(mark.label, height));
    g.drawText(mark.label, label, juce::Justification::centred, false);
    if (placed.named)
        g.drawText(mark.name, box.withTrimmedRight(height * padShare), juce::Justification::centredLeft, false);
}
} // namespace cueflag

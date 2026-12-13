// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "LibraryDivider.h"

#include "Palette.h"

namespace
{
// The grip: its width a share of the divider's (the mockup's 120 of 1904), its height of the divider's.
constexpr float gripWidthShare = 0.063f, gripHeightShare = 0.5f;
constexpr int dotsEachSide = 2; // five dots in all
} // namespace

LibraryDivider::LibraryDivider()
{
    setMouseCursor(juce::MouseCursor::UpDownResizeCursor);
    setRepaintsOnMouseActivity(true);
    setTooltip("Drag: the library's height (double click: as it was)");
}

juce::Rectangle<int> LibraryDivider::gripArea() const
{
    const auto width = juce::roundToInt((float)getWidth() * gripWidthShare);
    const auto height = std::max(2, juce::roundToInt((float)getHeight() * gripHeightShare));
    return getLocalBounds().withSizeKeepingCentre(width, height);
}

int LibraryDivider::dotPitch() const
{
    return 2 * gripArea().getHeight();
}

void LibraryDivider::paint(juce::Graphics& g)
{
    const auto grip = gripArea().toFloat();
    g.setColour(isMouseOverOrDragging() ? palette::textDim : palette::outline.brighter(0.4f));
    const auto diameter = grip.getHeight();
    const auto pitch = (float)dotPitch();
    for (int i = -dotsEachSide; i <= dotsEachSide; ++i)
        g.fillEllipse(juce::Rectangle<float>(diameter, diameter).withCentre({grip.getCentreX() + (float)i * pitch, grip.getCentreY()}));
}

void LibraryDivider::mouseDown(const juce::MouseEvent& event)
{
    grabbedAt = event.getPosition().y;
}

void LibraryDivider::mouseDrag(const juce::MouseEvent& event)
{
    if (onDrag == nullptr)
        return;
    const auto inParent = getY() + event.getPosition().y;
    onDrag(inParent - grabbedAt);
}

void LibraryDivider::mouseDoubleClick(const juce::MouseEvent&)
{
    if (onReset)
        onReset();
}

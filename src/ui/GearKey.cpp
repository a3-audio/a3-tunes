// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "GearKey.h"

#include "Palette.h"

#include <cmath>

namespace
{
// Shares of the key's side.
constexpr float cornerShare = 0.12f, outerShare = 0.3f, innerShare = 0.22f, holeShare = 0.1f;
constexpr int teeth = 8;
constexpr float toothShare = 0.45f; // of a tooth's pitch, its width at the rim

juce::Path gear(juce::Point<float> centre, float side)
{
    const auto outer = side * outerShare, inner = side * innerShare;
    const auto pitch = juce::MathConstants<float>::twoPi / (float)teeth;
    juce::Path path;
    for (int t = 0; t < teeth; ++t)
    {
        const auto mid = pitch * (float)t;
        const auto half = pitch * toothShare * 0.5f;
        const float angles[] = {mid - pitch * 0.5f, mid - half, mid - half, mid + half, mid + half};
        const float radii[] = {inner, inner, outer, outer, inner};
        for (int i = 0; i < 5; ++i)
        {
            const juce::Point<float> at(centre.x + radii[i] * std::sin(angles[i]), centre.y - radii[i] * std::cos(angles[i]));
            if (t == 0 && i == 0)
                path.startNewSubPath(at);
            else
                path.lineTo(at);
        }
    }
    path.closeSubPath();
    const auto hole = side * holeShare;
    path.addEllipse(centre.x - hole, centre.y - hole, hole * 2.0f, hole * 2.0f);
    path.setUsingNonZeroWinding(false);
    return path;
}
} // namespace

GearKey::GearKey() : juce::Button("Settings")
{
    setTooltip("Settings: library folders, separation, preview, output (Ctrl+,)");
    setWantsKeyboardFocus(false);
}

void GearKey::paintButton(juce::Graphics& g, bool highlighted, bool down)
{
    const auto bounds = getLocalBounds().toFloat();
    const auto side = std::min(bounds.getWidth(), bounds.getHeight());
    g.setColour(down ? palette::outline : palette::panel);
    g.fillRoundedRectangle(bounds.reduced(0.5f), side * cornerShare);
    g.setColour(palette::outline);
    g.drawRoundedRectangle(bounds.reduced(0.5f), side * cornerShare, 1.0f);
    g.setColour(highlighted ? palette::text : palette::textDim.brighter(0.3f));
    g.fillPath(gear(bounds.getCentre(), side));
}

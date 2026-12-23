// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "PhonesKey.h"

#include "Palette.h"
#include "Surface.h"

#include <algorithm>

namespace
{
// The mockup's headphone, 19 by 17 on a key 38 high.
constexpr float drawnWidth = 19.0f, drawnHeight = 17.0f, drawnOnKey = 38.0f;
constexpr float bowLine = 1.8f, bowLeft = 2.5f, bowRadius = 7.0f, bowFoot = 11.0f, bowShoulder = 8.5f;
constexpr float cupLeft = 1.0f, cupTop = 9.5f, cupWidth = 4.4f, cupHeight = 6.5f, cupCorner = 1.4f;

juce::Path headphone()
{
    juce::Path bow;
    bow.startNewSubPath(bowLeft, bowFoot);
    bow.lineTo(bowLeft, bowShoulder);
    bow.addCentredArc(bowLeft + bowRadius, bowShoulder, bowRadius, bowRadius, 0.0f, -juce::MathConstants<float>::halfPi,
                      juce::MathConstants<float>::halfPi);
    bow.lineTo(bowLeft + 2.0f * bowRadius, bowFoot);
    juce::Path path;
    juce::PathStrokeType(bowLine).createStrokedPath(path, bow);
    for (const auto left : {cupLeft, drawnWidth - cupLeft - cupWidth})
        path.addRoundedRectangle(left, cupTop, cupWidth, cupHeight, cupCorner);
    return path;
}
} // namespace

PhonesKey::PhonesKey(const juce::String& name) : juce::Button(name)
{
    setWantsKeyboardFocus(false);
}

void PhonesKey::paintButton(juce::Graphics& g, bool highlighted, bool down)
{
    keyface::Condition condition;
    condition.enabled = isEnabled();
    condition.over = highlighted;
    condition.down = down;
    condition.lit = getToggleState();
    const auto face = keyface::faceOf(keyface::stateOf(condition), palette::lit);
    const auto bounds = getLocalBounds().toFloat();
    surface::paintKey(g, bounds, face);
    const auto scale = std::min(bounds.getHeight() / drawnOnKey, bounds.getWidth() / (2.0f * drawnWidth));
    const auto corner = bounds.getCentre() - juce::Point<float>(drawnWidth, drawnHeight) * (scale * 0.5f);
    g.setColour(face.inkSeen());
    g.fillPath(headphone(), juce::AffineTransform::scale(scale).translated(corner));
}

// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "ListRow.h"

#include "Palette.h"

namespace
{
constexpr float disabledAlpha = 0.45f; // as a key's (KeyFace)

juce::Colour groundOf(const listrow::State& state)
{
    if (state.selected)
        return palette::rowSelected;
    if (state.hover && state.enabled)
        return palette::rowHover;
    return state.odd ? palette::rowOdd : palette::well;
}
} // namespace

listrow::Face listrow::faceOf(const State& state)
{
    const auto alpha = state.enabled ? 1.0f : disabledAlpha;
    const auto ink = state.selected ? palette::inkBright : palette::text;
    const auto sideInk = state.selected ? palette::original : palette::textDim;
    return {groundOf(state), ink.withMultipliedAlpha(alpha), sideInk.withMultipliedAlpha(alpha)};
}

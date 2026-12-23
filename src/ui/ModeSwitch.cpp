// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "ModeSwitch.h"

#include "Palette.h"
#include "Surface.h"

namespace
{
// The mockup's pill: 64 by 26 in a 92 wide tile; the knob 30 by 22 inside it; letters of its height.
constexpr float pillWidthShare = 0.7f, pillAspect = 26.0f / 64.0f, knobInset = 2.0f / 26.0f, letterShare = 0.55f;

// The side that plays: a lit key without a seat, it lies in the well. Disabled it is flat and says no channel.
keyface::Face sideFace(bool enabled, juce::Colour channel)
{
    auto face = keyface::faceOf(keyface::State::lit, channel);
    face.seat = juce::Colours::transparentBlack;
    if (enabled)
        return face;
    face.top = face.bottom = palette::textDim;
    face.topEdge = face.bottomEdge = juce::Colours::transparentBlack;
    face.alpha = keyface::disabledAlpha;
    return face;
}
} // namespace

ModeSwitch::ModeSwitch(juce::Colour channelColour) : juce::Button("S|O"), channel(channelColour)
{
    setWantsKeyboardFocus(false);
    setTooltip("S: the deck plays its stems; O: the original stereo track");
}

juce::Rectangle<float> ModeSwitch::pillArea() const
{
    const auto bounds = getLocalBounds().toFloat();
    auto width = bounds.getWidth() * pillWidthShare;
    auto height = width * pillAspect;
    if (height > bounds.getHeight())
    {
        height = bounds.getHeight();
        width = height / pillAspect;
    }
    return bounds.withSizeKeepingCentre(width, height);
}

void ModeSwitch::paintButton(juce::Graphics& g, bool highlighted, bool)
{
    const auto pill = pillArea();
    const auto radius = pill.getHeight() * 0.5f;
    surface::paintWell(g, pill, radius);
    if (highlighted && isEnabled())
    {
        g.setColour(palette::textDim);
        g.drawRoundedRectangle(pill.reduced(0.5f), radius, 1.0f);
    }

    const auto original = getToggleState();
    const auto inside = pill.reduced(pill.getHeight() * knobInset);
    const auto stems = inside.withWidth(inside.getWidth() * 0.5f);
    const auto stereo = inside.withTrimmedLeft(inside.getWidth() * 0.5f);
    const auto face = sideFace(isEnabled(), channel);
    surface::paintKey(g, original ? stereo : stems, face, stems.getHeight() * 0.5f);

    g.setFont(juce::FontOptions(pill.getHeight() * letterShare, juce::Font::bold));
    const auto rest = palette::textDim.withMultipliedAlpha(face.alpha);
    g.setColour(original ? rest : face.ink);
    g.drawText("S", stems, juce::Justification::centred, false);
    g.setColour(original ? face.ink : rest);
    g.drawText("O", stereo, juce::Justification::centred, false);
}

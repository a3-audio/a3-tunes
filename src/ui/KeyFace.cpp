// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "KeyFace.h"

#include "Palette.h"

namespace keyface
{
namespace
{
constexpr float litShade = 0.108f;       // a lit face: this much towards white at the top, towards black below
constexpr float litEdge = 0.35f;         // the edges of a bright face
constexpr float darkEdge = 0.5f;         // the lower edge of a grey face, and the shadow over a held one
constexpr float disabledAlpha = 0.45f;
constexpr float brightFace = 0.4f;       // from here a face is bright enough for the strong edges
constexpr float greyestSaturation = 0.2f;

Face greyFace(juce::Colour top, juce::Colour bottom, juce::Colour ink)
{
    return {top, bottom, palette::edgeLight, palette::seat.withAlpha(darkEdge), palette::seat, ink, 1.0f};
}

Face pressedFace()
{
    const auto none = juce::Colours::transparentBlack;
    return {palette::keyTop, palette::keyPressed, palette::seat.withAlpha(darkEdge), none, palette::seat, palette::inkBright, 1.0f};
}

Face disabledFace()
{
    const auto none = juce::Colours::transparentBlack;
    return {palette::key, palette::key, none, none, none, palette::text, disabledAlpha};
}

Face litFace(juce::Colour colour)
{
    auto face = greyFace(colour.interpolatedWith(juce::Colours::white, litShade),
                         colour.interpolatedWith(juce::Colours::black, litShade), palette::background);
    if (colour.getPerceivedBrightness() < brightFace)
        return face;
    face.topEdge = juce::Colours::white.withAlpha(litEdge);
    face.bottomEdge = palette::seat.withAlpha(litEdge);
    return face;
}
} // namespace

State stateOf(const Condition& key)
{
    if (!key.enabled)
        return State::disabled;
    if (key.down)
        return State::pressed;
    if (key.lit && !key.blinkDark)
        return State::lit;
    if (key.here)
        return State::here;
    return key.over ? State::hover : State::idle;
}

Face faceOf(State state, juce::Colour colour)
{
    switch (state)
    {
        case State::hover: return greyFace(palette::keyHoverTop, palette::keyHoverBottom, palette::text);
        case State::pressed: return pressedFace();
        case State::lit: return litFace(colour);
        case State::here: return greyFace(palette::keyHereTop, palette::keyHereBottom, palette::inkBright);
        case State::disabled: return disabledFace();
        case State::idle: break;
    }
    return greyFace(palette::keyTop, palette::key, palette::text);
}

bool isPlainGround(juce::Colour colour)
{
    return colour.getSaturation() < greyestSaturation && colour.getBrightness() <= palette::outline.getBrightness();
}
} // namespace keyface

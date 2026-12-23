// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
// What a key looks like in each state, as colours only: no Graphics, no component. Surface.h paints a face.
// A key is raised (lighter at the top); held, its gradient turns over; colour says whose it is or what is running.
#pragma once

#include <juce_graphics/juce_graphics.h>

namespace keyface
{
enum class State { idle, hover, pressed, lit, here, disabled };

struct Condition
{
    bool enabled = true;
    bool down = false;
    bool over = false;
    bool lit = false;       // on, in a colour of its own
    bool here = false;      // the page or view shown now
    bool blinkDark = false; // the dark half of a blinking key's beat: whoever makes it blink gives the phase
};

State stateOf(const Condition&);

// A disabled part's ink and ground: this much of a working one's.
inline constexpr float disabledAlpha = 0.45f;

struct Face
{
    juce::Colour top, bottom;         // the gradient
    juce::Colour topEdge, bottomEdge; // the hairlines inside the face; transparent: none
    juce::Colour seat;                // the dark ring the key sits in
    juce::Colour ink;
    float alpha = 1.0f; // of the whole key, its ink included

    juce::Colour inkSeen() const { return ink.withMultipliedAlpha(alpha); }
};

// `colour`: what a lit key is lit in; the other states do not use it.
Face faceOf(State, juce::Colour colour);

// A dark grey, as an owner's button colour: the key's plain ground, not a colour with a meaning.
bool isPlainGround(juce::Colour);
} // namespace keyface

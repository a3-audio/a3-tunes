// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "ui/KeyFace.h"
#include "ui/Palette.h"

#include <gtest/gtest.h>

using keyface::Condition;
using keyface::State;

namespace
{
int distance(juce::Colour a, juce::Colour b)
{
    return std::max({std::abs(a.getRed() - b.getRed()), std::abs(a.getGreen() - b.getGreen()), std::abs(a.getBlue() - b.getBlue())});
}

State stateWith(void (*change)(Condition&))
{
    Condition c;
    change(c);
    return keyface::stateOf(c);
}
} // namespace

TEST(KeyFace, AKeyAtRestIsIdleAndTheMouseMakesItHover)
{
    EXPECT_EQ(keyface::stateOf({}), State::idle);
    EXPECT_EQ(stateWith([](Condition& c) { c.over = true; }), State::hover);
}

TEST(KeyFace, PressedWinsOverLitAndHere)
{
    EXPECT_EQ(stateWith([](Condition& c) { c.down = c.lit = true; }), State::pressed);
    EXPECT_EQ(stateWith([](Condition& c) { c.down = c.here = c.over = true; }), State::pressed);
}

TEST(KeyFace, LitAndHereHaveNoHover)
{
    EXPECT_EQ(stateWith([](Condition& c) { c.over = c.lit = true; }), State::lit);
    EXPECT_EQ(stateWith([](Condition& c) { c.over = c.here = true; }), State::here);
}

TEST(KeyFace, DisabledHasNoOtherState)
{
    EXPECT_EQ(stateWith([](Condition& c) { c.enabled = false; c.over = c.down = c.lit = c.here = true; }), State::disabled);
}

TEST(KeyFace, TheDarkHalfOfABlinkIsTheIdleKey)
{
    EXPECT_EQ(stateWith([](Condition& c) { c.lit = c.blinkDark = true; }), State::idle);
    EXPECT_EQ(stateWith([](Condition& c) { c.lit = true; }), State::lit) << "the light half";
}

TEST(KeyFace, IdleIsLitFromAbove)
{
    const auto face = keyface::faceOf(State::idle, {});
    EXPECT_EQ(face.top, palette::keyTop);
    EXPECT_EQ(face.bottom, palette::key);
    EXPECT_EQ(face.topEdge, palette::edgeLight);
    EXPECT_FALSE(face.bottomEdge.isTransparent());
    EXPECT_EQ(face.seat, palette::seat);
    EXPECT_EQ(face.ink, palette::text);
}

TEST(KeyFace, PressedTurnsTheGradientOverAndLosesItsLight)
{
    const auto face = keyface::faceOf(State::pressed, {});
    EXPECT_EQ(face.top, palette::keyTop);
    EXPECT_EQ(face.bottom, palette::keyPressed);
    EXPECT_LT(face.topEdge.getBrightness(), 0.2f) << "a shadow at the top, no light";
    EXPECT_TRUE(face.bottomEdge.isTransparent());
    EXPECT_EQ(face.ink, palette::inkBright);
}

TEST(KeyFace, HoverAndHereHaveTheirOwnGrounds)
{
    const auto hover = keyface::faceOf(State::hover, {});
    EXPECT_EQ(hover.top, palette::keyHoverTop);
    EXPECT_EQ(hover.bottom, palette::keyHoverBottom);
    const auto here = keyface::faceOf(State::here, {});
    EXPECT_EQ(here.top, palette::keyHereTop);
    EXPECT_EQ(here.bottom, palette::keyHereBottom);
    EXPECT_EQ(here.ink, palette::inkBright);
}

// The mockup's own pairs: one rule makes them all from the colour.
TEST(KeyFace, LitTakesTheColourGiven)
{
    struct Lit
    {
        juce::uint32 colour, top, bottom;
    };
    for (const auto& l : {Lit{0xffff8a3d, 0xffff9752, 0xffe47b36}, Lit{0xff4da3ff, 0xff60adff, 0xff4592e4},
                          Lit{0xff3ec27f, 0xff53c98d, 0xff37ad71}, Lit{0xffe0566b, 0xffe3687b, 0xffc84d60},
                          Lit{0xffb7bac0, 0xffbfc1c7, 0xffa3a6ab}})
    {
        const auto face = keyface::faceOf(State::lit, juce::Colour(l.colour));
        EXPECT_LE(distance(face.top, juce::Colour(l.top)), 1) << face.top.toString();
        EXPECT_LE(distance(face.bottom, juce::Colour(l.bottom)), 1) << face.bottom.toString();
        EXPECT_EQ(face.ink, palette::background);
    }
}

TEST(KeyFace, ADarkLitColourKeepsTheQuietEdge)
{
    EXPECT_EQ(keyface::faceOf(State::lit, palette::recIdle).topEdge, palette::edgeLight);
    EXPECT_GT(keyface::faceOf(State::lit, palette::selected).topEdge.getFloatAlpha(), 0.3f);
}

TEST(KeyFace, DisabledIsFlatAndFaint)
{
    const auto face = keyface::faceOf(State::disabled, palette::selected);
    EXPECT_EQ(face.top, palette::key);
    EXPECT_EQ(face.bottom, palette::key);
    EXPECT_TRUE(face.topEdge.isTransparent());
    EXPECT_TRUE(face.seat.isTransparent());
    EXPECT_NEAR(face.alpha, 0.45f, 0.001f);
}

TEST(KeyFace, TheGreysAreGroundsAndTheColoursAreNot)
{
    for (const auto grey : {palette::background, palette::panel, palette::key, palette::outline})
        EXPECT_TRUE(keyface::isPlainGround(grey)) << grey.toString();
    for (const auto meaning : {palette::selected, palette::section, palette::recIdle, palette::text, palette::original,
                               palette::key.interpolatedWith(palette::stem(3), 0.35f)})
        EXPECT_FALSE(keyface::isPlainGround(meaning)) << meaning.toString();
}

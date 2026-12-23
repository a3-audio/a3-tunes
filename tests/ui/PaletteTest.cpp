// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "ui/Palette.h"

#include <gtest/gtest.h>

#include <cmath>

namespace
{
double channel(juce::uint8 value)
{
    const auto c = value / 255.0;
    return c <= 0.03928 ? c / 12.92 : std::pow((c + 0.055) / 1.055, 2.4);
}

double luminance(juce::Colour c)
{
    return 0.2126 * channel(c.getRed()) + 0.7152 * channel(c.getGreen()) + 0.0722 * channel(c.getBlue());
}

// WCAG's contrast ratio; 4.5 is its limit for normal text.
double contrast(juce::Colour ink, juce::Colour ground)
{
    const auto a = luminance(ink), b = luminance(ground);
    return (std::max(a, b) + 0.05) / (std::min(a, b) + 0.05);
}
} // namespace

TEST(Palette, TheSurfaceRolesHaveTheMockupsValues)
{
    EXPECT_EQ(palette::keyTop, juce::Colour(0xff34363b));
    EXPECT_EQ(palette::key, juce::Colour(0xff26282c));
    EXPECT_EQ(palette::keyHoverTop, juce::Colour(0xff3f4247));
    EXPECT_EQ(palette::keyHoverBottom, juce::Colour(0xff303237));
    EXPECT_EQ(palette::keyPressed, juce::Colour(0xff4c4f53));
    EXPECT_EQ(palette::keyHereTop, juce::Colour(0xff54575b));
    EXPECT_EQ(palette::keyHereBottom, juce::Colour(0xff3f4247));
    EXPECT_EQ(palette::seat, juce::Colour(0xff121315));
    EXPECT_EQ(palette::well, juce::Colour(0xff08090a));
    EXPECT_EQ(palette::panelTop, juce::Colour(0xff212327));
    EXPECT_EQ(palette::panelBottom, juce::Colour(0xff1a1b1e));
    EXPECT_EQ(palette::rowHover, juce::Colour(0xff26282c));
    EXPECT_EQ(palette::rowSelected, juce::Colour(0xff3f4247));
    EXPECT_NEAR(palette::edgeLight.getFloatAlpha(), 0.16f, 0.005f);
    EXPECT_EQ(palette::cue, juce::Colour(0xffff8a3d));
    EXPECT_EQ(palette::play, juce::Colour(0xff3ec27f));
}

TEST(Palette, EveryInkIsReadableOnItsGround)
{
    struct Pair
    {
        const char* what;
        juce::Colour ink, ground;
    };
    const Pair pairs[] = {{"idle key", palette::text, palette::keyTop},
                          {"hover key", palette::text, palette::keyHoverTop},
                          {"held key", palette::inkBright, palette::keyPressed},
                          {"here", palette::inkBright, palette::keyHereTop},
                          {"CUE at rest", palette::cue, palette::keyTop},
                          {"PLAY at rest", palette::play, palette::keyTop},
                          {"DELETE", palette::deleteInk, palette::keyTop},
                          {"lit", palette::background, palette::lit},
                          {"lit CUE", palette::background, palette::cue},
                          {"lit PLAY", palette::background, palette::play},
                          {"lit deck B", palette::background, palette::deckB},
                          {"lit MUTE", palette::background, palette::rec},
                          {"selected row", palette::inkBright, palette::rowSelected},
                          {"hint in a well", palette::textDim, palette::well},
                          {"caption on a tile", palette::textDim, palette::panelTop},
                          {"a meter's number", palette::original, palette::panelTop}};
    for (const auto& p : pairs)
        EXPECT_GE(contrast(p.ink, p.ground), 4.5) << p.what;
}

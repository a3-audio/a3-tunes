// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "ui/DeskLook.h"
#include "ui/DeskMeter.h"
#include "UiTestImages.h"

#include <gtest/gtest.h>

#include <cmath>

// The a3-desk's meter and fader as Tunes draws them (mockup play-mirrored): pixels, not promises.
namespace
{
int distance(juce::Colour a, juce::Colour b)
{
    return std::abs(a.getRed() - b.getRed()) + std::abs(a.getGreen() - b.getGreen()) + std::abs(a.getBlue() - b.getBlue());
}

juce::Image canvas(int w, int h, std::function<void(juce::Graphics&)> draw)
{
    juce::Image image(juce::Image::ARGB, w, h, true);
    juce::Graphics g(image);
    g.fillAll(juce::Colours::black);
    draw(g);
    return image;
}
} // namespace

TEST(DeskMeter, TheZonesRunGreenYellowOrangeRedBottomUp)
{
    constexpr int n = 50;
    EXPECT_EQ(deskdraw::zoneOf(0, n), deskdraw::Zone::green);
    EXPECT_EQ(deskdraw::zoneOf(28, n), deskdraw::Zone::green);
    EXPECT_EQ(deskdraw::zoneOf(30, n), deskdraw::Zone::yellow);
    EXPECT_EQ(deskdraw::zoneOf(40, n), deskdraw::Zone::orange);
    EXPECT_EQ(deskdraw::zoneOf(49, n), deskdraw::Zone::red);
    for (int i = 1; i < n; ++i)
        EXPECT_GE((int)deskdraw::zoneOf(i, n), (int)deskdraw::zoneOf(i - 1, n)) << "never back down, " << i;
}

TEST(DeskMeter, ALevelLightsSegmentsOnTheDecibelScale)
{
    EXPECT_EQ(deskdraw::segmentsLit(0.0f, 40), 0);
    EXPECT_EQ(deskdraw::segmentsLit(1.0f, 40), 40) << "0 dBFS: all";
    EXPECT_EQ(deskdraw::segmentsLit(4.0f, 40), 40);
    EXPECT_EQ(deskdraw::segmentsLit(std::pow(10.0f, -30.0f / 20.0f), 40), 20) << "half the dB scale";
    EXPECT_EQ(deskdraw::segmentsLit(std::pow(10.0f, -59.0f / 20.0f), 40), 1) << "above the floor: one";
}

// Lit segments in their zone's colour, unlit ones a dark trace of it; the held peak above the lit ones.
TEST(DeskMeter, PaintsLitSegmentsInTheirColourAndTheRestAsATrace)
{
    constexpr int n = 20;
    const juce::Rectangle<float> well(10.0f, 10.0f, 30.0f, 200.0f);
    const auto image = canvas(50, 220, [&](juce::Graphics& g) { deskdraw::paintBar(g, well, n, 8, 12); });
    const auto colourAt = [&](int index) {
        return image.getPixelAt(juce::roundToInt(deskdraw::segmentArea(well, n, index).getCentreX()),
                                juce::roundToInt(deskdraw::segmentArea(well, n, index).getCentreY()));
    };
    EXPECT_LT(distance(colourAt(0), deskdraw::colourOf(deskdraw::Zone::green)), 10);
    EXPECT_LT(distance(colourAt(7), deskdraw::colourOf(deskdraw::Zone::green)), 10);
    EXPECT_GT(distance(colourAt(9), deskdraw::colourOf(deskdraw::Zone::green)), 200) << "unlit: a trace";
    EXPECT_LT(colourAt(9).getBrightness(), 0.3f);
    const auto held = deskdraw::segmentArea(well, n, 11);
    const auto heldColour = image.getPixelAt(juce::roundToInt(held.getCentreX()), juce::roundToInt(held.getY()));
    EXPECT_LT(distance(heldColour, deskdraw::colourOf(deskdraw::zoneOf(11, n))), 10) << "the held line";
    EXPECT_LT(deskdraw::segmentArea(well, n, 1).getBottom(), deskdraw::segmentArea(well, n, 0).getY() + 0.01f)
        << "bottom up, a dark gap between";
}

TEST(DeskMeter, TheCapCarriesTheChannelsLineOverAGreyBody)
{
    const juce::Colour blue(0xff4da3ff);
    const juce::Rectangle<float> cap(5.0f, 20.0f, 80.0f, 30.0f);
    const auto image = canvas(90, 70, [&](juce::Graphics& g) { deskdraw::paintFaderCap(g, cap, blue); });
    EXPECT_LT(distance(image.getPixelAt(45, 35), blue), 10) << "the line across the middle";
    const auto body = image.getPixelAt(45, 23);
    EXPECT_LT(std::abs(body.getRed() - body.getBlue()), 12) << "grey";
    EXPECT_GT(body.getBrightness(), 0.4f);
    EXPECT_GT(image.getPixelAt(45, 23).getBrightness(), image.getPixelAt(45, 47).getBrightness()) << "lighter on top";
}

// As the mockup: the ticks at the tile's edges, clear of the meter's well in the middle; the slot a thin
// dark line down the middle, over the meter.
TEST(DeskMeter, TheSlotIsDarkWithTicksAtTheEdges)
{
    const juce::Rectangle<float> bounds(0.0f, 0.0f, 100.0f, 200.0f);
    const juce::Colour ground(0xff1c1d20);
    const auto image = canvas(100, 201, [&](juce::Graphics& g) {
        g.fillAll(ground);
        deskdraw::paintFaderSlot(g, bounds);
    });
    EXPECT_LT(image.getPixelAt(50, 100).getBrightness(), ground.getBrightness() * 0.7f) << "the slot";
    int ticksLeft = 0, ticksRight = 0, ticksInTheWell = 0;
    for (int y = 0; y < 201; ++y)
    {
        ticksLeft += image.getPixelAt(7, y).getBrightness() > 0.25f ? 1 : 0;
        ticksRight += image.getPixelAt(92, y).getBrightness() > 0.25f ? 1 : 0;
        for (int x = 26; x <= 74; ++x)
            ticksInTheWell += image.getPixelAt(x, y).getBrightness() > 0.25f ? 1 : 0;
    }
    EXPECT_GE(ticksLeft, 11);
    EXPECT_EQ(ticksLeft, ticksRight) << "mirrored either side";
    EXPECT_EQ(ticksInTheWell, 0) << "the well (the middle 44/92) stays clear";
}

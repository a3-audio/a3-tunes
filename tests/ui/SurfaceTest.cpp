// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "ui/EditPage.h"
#include "ui/Palette.h"
#include "ui/Surface.h"

#include <gtest/gtest.h>

#include <functional>

namespace
{
constexpr int width = 60, height = 38;

juce::Image paint(const std::function<void(juce::Graphics&, juce::Rectangle<float>)>& draw,
                  juce::Colour behind = palette::panel)
{
    juce::Image image(juce::Image::ARGB, width, height, true);
    juce::Graphics g(image);
    g.fillAll(behind);
    draw(g, image.getBounds().toFloat());
    return image;
}

juce::Image keyIn(keyface::State state, juce::Colour colour = {})
{
    return paint([&](juce::Graphics& g, juce::Rectangle<float> area) { surface::paintKey(g, area, keyface::faceOf(state, colour)); });
}

float brightnessAt(const juce::Image& image, int y) { return image.getPixelAt(width / 2, y).getBrightness(); }
} // namespace

TEST(Surface, AKeysCornerGrowsWithItAndFitsANarrowOne)
{
    EXPECT_NEAR(surface::keyCorner({0.0f, 0.0f, 100.0f, 40.0f}), 6.0f, 0.01f);
    EXPECT_NEAR(surface::keyCorner({0.0f, 0.0f, 100.0f, 80.0f}), 12.0f, 0.01f);
    EXPECT_LE(surface::keyCorner({0.0f, 0.0f, 6.0f, 80.0f}), 3.0f);
}

// A key in a tile in a frame: their round corners run parallel, each as much larger as it lies further out.
TEST(Surface, ATilesAndAFramesCornersFollowTheKeys)
{
    const auto key = surface::keyCorner({0.0f, 0.0f, 100.0f, 38.0f});
    const auto tile = surface::tileCorner(38.0f, 7.0f);
    EXPECT_NEAR(tile, key + 7.0f, 0.01f);
    EXPECT_NEAR(surface::frameCorner(tile, 7.0f, 2.0f), tile + 9.0f, 0.01f);
}

TEST(Surface, AKeyIsRaised)
{
    const auto image = keyIn(keyface::State::idle);
    EXPECT_EQ(image.getPixelAt(width / 2, 0), palette::seat) << "the seat above";
    EXPECT_EQ(image.getPixelAt(0, height / 2), palette::seat) << "the seat beside";
    EXPECT_GT(brightnessAt(image, 1), brightnessAt(image, 3) + 0.05f) << "the light edge on top";
    EXPECT_GT(brightnessAt(image, 4), brightnessAt(image, height - 5) + 0.02f) << "lighter at the top";
    EXPECT_LT(brightnessAt(image, height - 2), brightnessAt(image, height - 4) - 0.02f) << "the dark edge below";
    EXPECT_EQ(image.getPixelAt(0, 0), palette::panel) << "round corners leave the tile alone";
}

TEST(Surface, AHeldKeyIsTurnedOver)
{
    const auto image = keyIn(keyface::State::pressed);
    EXPECT_LT(brightnessAt(image, 4), brightnessAt(image, height - 5) - 0.02f);
    EXPECT_LT(brightnessAt(image, 1), brightnessAt(image, 3)) << "a shadow under the upper edge";
}

TEST(Surface, ADisabledKeyIsFlatAndHasNoSeat)
{
    const auto image = keyIn(keyface::State::disabled);
    EXPECT_EQ(image.getPixelAt(width / 2, 4), image.getPixelAt(width / 2, height - 5));
    EXPECT_EQ(image.getPixelAt(width / 2, 0), palette::panel);
}

TEST(Surface, AWellIsDarkerThanItsTileWithALightLipBelow)
{
    const auto image = paint([](juce::Graphics& g, juce::Rectangle<float> area) { surface::paintWell(g, area, 4.0f); });
    EXPECT_EQ(image.getPixelAt(width / 2, height / 2), palette::well);
    EXPECT_LE(brightnessAt(image, 0), palette::well.getBrightness()) << "shadow under the upper edge";
    EXPECT_GT(brightnessAt(image, height - 1), palette::panel.getBrightness()) << "the lip";
}

TEST(Surface, ATileHasAGradientAndAFaintUpperEdge)
{
    const auto image = paint([](juce::Graphics& g, juce::Rectangle<float> area) { surface::paintTile(g, area, 6.0f); },
                             palette::background);
    EXPECT_GT(brightnessAt(image, 3), brightnessAt(image, height - 4) + 0.01f);
    EXPECT_GT(brightnessAt(image, 1), brightnessAt(image, 3));
}

TEST(Surface, TheEditPagesTilesAreThisTile)
{
    editpage::Keys keys;
    keys.gap = 6;
    const auto tile = paint([&](juce::Graphics& g, juce::Rectangle<float> area) { editpage::paintBox(g, area.toNearestInt(), keys); },
                            palette::background);
    EXPECT_GT(brightnessAt(tile, 3), brightnessAt(tile, height - 4) + 0.01f) << "a gradient";
    EXPECT_EQ(tile.getPixelAt(0, height / 2), palette::seat) << "no outline";
}

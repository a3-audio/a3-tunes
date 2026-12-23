// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "ui/DualView.h"
#include "ui/JumpTile.h"
#include "ui/KeyFace.h"
#include "ui/Palette.h"
#include "UiTestImages.h"

#include <gtest/gtest.h>

#include <vector>

namespace
{
constexpr auto down = juce::Button::buttonDown, up = juce::Button::buttonNormal;

struct JumpTileTest : ::testing::Test
{
    JumpTile tile{"A"};
    std::vector<int> jumps;
    std::vector<int> sizes;

    JumpTileTest()
    {
        tile.onJump = [this](beatjump::Direction way) { jumps.push_back((int)way); };
        tile.onSize = [this](int beats) { sizes.push_back(beats); };
        layAs({1366, 742});
        tile.setVisible(true);
        tile.show({true, 16});
    }

    void layAs(juce::Point<int> page)
    {
        const auto layout = dualview::layoutFor({0, 0, page.x, page.y}, 24, {}, true);
        tile.setGap(layout.gap);
        tile.setSize(layout.deck[0].jumpTile.getWidth(), layout.deck[0].jumpTile.getHeight());
    }

    std::vector<juce::Component*> keys() { return {&tile.backKey(), &tile.sizeKey(), &tile.forwardKey()}; }

    juce::Image picture()
    {
        juce::Image image(juce::Image::ARGB, tile.getWidth(), tile.getHeight(), true);
        juce::Graphics g(image);
        g.fillAll(palette::panel);
        tile.paintEntireComponent(g, true);
        return image;
    }

    static int inkOn(const juce::Image& image, juce::Rectangle<int> area, juce::Colour ink)
    {
        int count = 0;
        for (int y = area.getY(); y < area.getBottom(); ++y)
            for (int x = area.getX(); x < area.getRight(); ++x)
                count += image.getPixelAt(x, y) == ink ? 1 : 0;
        return count;
    }
};
} // namespace

TEST_F(JumpTileTest, ThreeKeysFillTheirTileWithoutOverlap)
{
    for (const auto page : {juce::Point<int>{1366, 742}, juce::Point<int>{1920, 1054}})
    {
        layAs(page);
        auto right = 0;
        for (auto* key : keys())
        {
            EXPECT_GT(key->getX(), right) << key->getName();
            EXPECT_GE(key->getWidth(), 20) << key->getName() << ": as wide as a bend key";
            EXPECT_EQ(key->getHeight(), 38) << key->getName() << ": a key's height";
            right = key->getRight();
        }
        EXPECT_LT(right, tile.getWidth());
        EXPECT_LE(juce::GlyphArrangement::getStringWidth(juce::Font(juce::FontOptions(16.0f)), "32"), (float)tile.sizeKey().getWidth());
    }
}

// The arrows are the way they go: a triangle's mass lies at its base.
TEST_F(JumpTileTest, PaintsItsArrowsAndTheSize)
{
    const auto image = picture();
    const auto halves = [&](juce::Component& key) {
        const auto left = key.getBounds().withWidth(key.getWidth() / 2);
        const auto right = key.getBounds().withLeft(key.getRight() - key.getWidth() / 2);
        return std::pair{inkOn(image, left, palette::text), inkOn(image, right, palette::text)};
    };
    const auto back = halves(tile.backKey()), forward = halves(tile.forwardKey());
    EXPECT_GT(back.second, back.first * 3 / 2);
    EXPECT_GT(forward.first, forward.second * 3 / 2);
    EXPECT_GT(back.second, 20);
    EXPECT_EQ(tile.sizeKey().getButtonText(), "16");
    tile.show({true, 32});
    const auto other = picture();
    int changed = 0;
    for (int y = 0; y < image.getHeight(); ++y)
        for (int x = 0; x < image.getWidth(); ++x)
            if (image.getPixelAt(x, y) != other.getPixelAt(x, y))
            {
                ++changed;
                EXPECT_TRUE(tile.sizeKey().getBounds().contains(x, y));
            }
    EXPECT_GT(changed, 5) << "the number is painted";
}

TEST_F(JumpTileTest, IsGreyWithoutAGrid)
{
    tile.show({false, 16});
    const auto image = picture();
    for (auto* key : keys())
    {
        EXPECT_FALSE(key->isEnabled()) << key->getName();
        EXPECT_EQ(inkOn(image, key->getBounds(), palette::text), 0) << key->getName();
    }
    EXPECT_TRUE(tile.backKey().getTooltip().contains("grid"));
}

// On the press, once: a touch arrives twice (the touch, then its emulated mouse) while the key is down.
TEST_F(JumpTileTest, AnArrowJumpsOnceOnItsPress)
{
    tile.forwardKey().setState(down);
    tile.forwardKey().setState(down);
    EXPECT_EQ(jumps, std::vector<int>({1}));
    tile.forwardKey().setState(up);
    EXPECT_EQ(jumps, std::vector<int>({1})) << "the release is none";
    tile.backKey().setState(down);
    tile.backKey().setState(up);
    EXPECT_EQ(jumps, std::vector<int>({1, -1}));
}

TEST_F(JumpTileTest, TheSizeStepsFrom1To32)
{
    tile.onSize = [this](int beats) {
        sizes.push_back(beats);
        tile.show({true, beats});
    };
    for (int tap = 0; tap < 6; ++tap)
        tile.sizeKey().onClick();
    EXPECT_EQ(sizes, std::vector<int>({32, 1, 2, 4, 8, 16}));
}

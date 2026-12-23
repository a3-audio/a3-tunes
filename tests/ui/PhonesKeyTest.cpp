// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "ui/KeyFace.h"
#include "ui/Palette.h"
#include "ui/PhonesKey.h"
#include "UiTestImages.h"

#include <gtest/gtest.h>

namespace
{
juce::Image pictureOf(PhonesKey& key)
{
    return key.createComponentSnapshot(key.getLocalBounds(), false, 1.0f);
}

int pixelsOf(const juce::Image& image, juce::Colour ink)
{
    int count = 0;
    for (int y = 0; y < image.getHeight(); ++y)
        for (int x = 0; x < image.getWidth(); ++x)
            count += image.getPixelAt(x, y) == ink ? 1 : 0;
    return count;
}
} // namespace

// The smallest and the largest key the grid gives it.
TEST(PhonesKey, PaintsAHeadphoneOnAKey)
{
    for (const auto size : {juce::Point<int>{42, 38}, juce::Point<int>{70, 38}})
    {
        PhonesKey key("A headphones");
        key.setSize(size.x, size.y);
        const auto image = pictureOf(key);
        const auto ink = pixelsOf(image, palette::text);
        EXPECT_GT(ink, size.y) << size.x << ": the cups";
        EXPECT_LT(ink, size.x * size.y / 4) << size.x;
        // Two cups with nothing between them, one bow over them.
        const auto at = [&](float x, float y) {
            return image.getPixelAt(juce::roundToInt((float)size.x * 0.5f + (float)size.y * x), juce::roundToInt((float)size.y * y));
        };
        EXPECT_EQ(at(-0.18f, 0.62f), palette::text) << size.x;
        EXPECT_EQ(at(0.17f, 0.62f), palette::text) << size.x;
        EXPECT_NE(at(0.0f, 0.62f), palette::text) << size.x;
        // Even: what is left of the middle is right of it.
        EXPECT_NEAR(uitest::pixelsUnlike(image.getClippedImage({4, 4, size.x / 2 - 4, size.y - 8}), {0, 0, size.x, size.y}, palette::key),
                    uitest::pixelsUnlike(image.getClippedImage({size.x / 2, 4, size.x / 2 - 4, size.y - 8}), {0, 0, size.x, size.y},
                                         palette::key),
                    size.y);
    }
}

TEST(PhonesKey, LitItIsTheNeutralOfOnWithDarkInk)
{
    PhonesKey key("A headphones");
    key.setSize(49, 38);
    key.setToggleState(true, juce::dontSendNotification);
    const auto image = pictureOf(key);
    const auto face = keyface::faceOf(keyface::State::lit, palette::lit);
    const auto ground = image.getPixelAt(6, 19);
    EXPECT_LE(ground.getBrightness(), face.top.getBrightness() + 0.01f);
    EXPECT_GE(ground.getBrightness(), face.bottom.getBrightness() - 0.01f);
    EXPECT_LT(ground.getSaturation(), 0.2f) << "no deck's colour, and not CUE's orange";
    EXPECT_GT(pixelsOf(image, face.ink), 20);
}

TEST(PhonesKey, HeldAndDisabledLookDifferent)
{
    PhonesKey key("A headphones");
    key.setSize(49, 38);
    const auto idle = pictureOf(key);
    key.setState(juce::Button::buttonDown);
    const auto held = pictureOf(key);
    key.setState(juce::Button::buttonNormal);
    key.setEnabled(false);
    const auto disabled = pictureOf(key);
    EXPECT_EQ(pixelsOf(idle, palette::inkBright), 0);
    EXPECT_GT(pixelsOf(held, palette::inkBright), 20);
    EXPECT_EQ(pixelsOf(disabled, palette::text), 0) << "its ink is dimmed";
}

// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "ui/GearKey.h"
#include "ui/Palette.h"
#include "ui/TabBar.h"
#include "UiTestImages.h"

#include <gtest/gtest.h>

#include <vector>

using tabs::Effect;
using tabs::Sub;
using tabs::Tab;

namespace
{
constexpr int barWidth = 700, barHeight = 47; // the key row's left part at 1920 x 1080 (mockup play-mirrored)

juce::Image paint(TabBar& bar)
{
    bar.setBounds(0, 0, barWidth, barHeight);
    return bar.createComponentSnapshot(bar.getLocalBounds(), false, 1.0f);
}

// The colour most of the key's inner pixels have: its face.
juce::Colour faceOf(const juce::Image& image, juce::Rectangle<int> key)
{
    return image.getPixelAt(key.getX() + key.getWidth() / 6, key.getY() + key.getHeight() / 5);
}

int distance(juce::Colour a, juce::Colour b)
{
    return std::abs(a.getRed() - b.getRed()) + std::abs(a.getGreen() - b.getGreen()) + std::abs(a.getBlue() - b.getBlue());
}
} // namespace

TEST(TabBar, ShowsLiveThenTheEditorsSubKeysAndNoEditKey)
{
    TabBar bar;
    paint(bar);
    const auto& live = bar.key(Tab::play);
    EXPECT_EQ(live.getButtonText(), "LIVE");
    EXPECT_TRUE(live.isVisible());
    EXPECT_TRUE(live.isEnabled());
    EXPECT_EQ(live.getHeight(), barHeight) << "the key row's height";
    EXPECT_TRUE(const_cast<juce::TextButton&>(live).getTooltip().isNotEmpty());
    EXPECT_FALSE(bar.key(Tab::edit).isVisible()) << "no EDIT key: its sub-keys are the way in";
    int x = live.getRight();
    for (const auto sub : {Sub::threeD, Sub::grid, Sub::cue, Sub::stem, Sub::tags})
    {
        const auto& key = bar.key(sub);
        EXPECT_TRUE(key.isVisible()) << tabs::TabModel::name(sub) << " on every page";
        EXPECT_GT(key.getX(), x) << "left to right";
        EXPECT_EQ(key.getHeight(), barHeight);
        EXPECT_EQ(key.isEnabled(), tabs::TabModel::enabled(sub));
        x = key.getRight();
    }
    EXPECT_FALSE(bar.key(Sub::threeD).getToggleState()) << "nothing lit on the LIVE page but LIVE";
    EXPECT_TRUE(live.getToggleState());
    EXPECT_EQ(bar.getNumChildComponents(), tabs::tabCount + tabs::subCount) << "no hint line, no other keys";
}

TEST(TabBar, AKeyAsksTheModelAndTheWindowHearsTheEffect)
{
    TabBar bar;
    std::vector<Effect> heard;
    bar.onEffect = [&heard](Effect effect) { heard.push_back(effect); };
    bar.select(Tab::play);
    bar.select(Tab::edit);
    bar.select(Tab::edit);
    bar.select(Sub::cue);
    bar.select(Sub::cue);
    bar.select(Tab::play);
    EXPECT_EQ(heard, (std::vector<Effect>{Effect::showPage, Effect::mark, Effect::showPage}))
        << "the lit key again says nothing";
    EXPECT_EQ(bar.model().active(), Tab::play);
}

TEST(TabBar, AClickOnAKeySelectsIt)
{
    TabBar bar;
    paint(bar);
    std::vector<Effect> heard;
    bar.onEffect = [&heard](Effect effect) { heard.push_back(effect); };
    const_cast<juce::TextButton&>(bar.key(Sub::threeD)).triggerClick();
    juce::MessageManager::getInstance()->runDispatchLoopUntil(50);
    EXPECT_EQ(bar.model().active(), Tab::edit);
    EXPECT_EQ(heard, std::vector<Effect>{Effect::showPage});
}

TEST(TabBar, PaintsTheLitKeyApartFromTheOther)
{
    TabBar bar;
    bar.select(Tab::edit);
    const auto image = paint(bar);
    const auto lit = faceOf(image, bar.key(Sub::threeD).getBounds());
    const auto other = faceOf(image, bar.key(Tab::play).getBounds());
    EXPECT_LT(distance(lit, palette::keyHereTop), 20) << lit.toDisplayString(false);
    EXPECT_LT(distance(other, palette::keyTop), 20) << other.toDisplayString(false);
}

TEST(TabBar, FitsTheSmallestWindow)
{
    TabBar bar;
    bar.select(Tab::edit);
    bar.setBounds(0, 0, 300, 40);
    EXPECT_TRUE(bar.getLocalBounds().contains(bar.key(Tab::play).getBounds()));
    EXPECT_TRUE(bar.getLocalBounds().contains(bar.key(Sub::cue).getBounds()));
}

// The gear key (MENU's successor): square, a drawn gear (no font glyph), a press tells the window.
TEST(GearKey, APressTellsTheWindowAndItPaintsAGear)
{
    GearKey gear;
    int pressed = 0;
    gear.onClick = [&pressed] { ++pressed; };
    gear.setBounds(0, 0, 47, 47);
    gear.triggerClick();
    juce::MessageManager::getInstance()->runDispatchLoopUntil(50);
    EXPECT_EQ(pressed, 1);
    EXPECT_TRUE(gear.getTooltip().isNotEmpty());
    const auto image = gear.createComponentSnapshot(gear.getLocalBounds(), false, 1.0f);
    const auto centre = gear.getLocalBounds().withSizeKeepingCentre(30, 30);
    EXPECT_GT(uitest::pixelsUnlike(image, centre, palette::panel), 150) << "a gear in the middle";
}

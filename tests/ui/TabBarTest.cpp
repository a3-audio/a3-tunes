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

TEST(TabBar, ShowsPlayAndEditOnly)
{
    TabBar bar;
    paint(bar);
    EXPECT_EQ(bar.key(Tab::play).getButtonText(), "PLAY");
    EXPECT_EQ(bar.key(Tab::edit).getButtonText(), "EDIT");
    for (const auto tab : {Tab::play, Tab::edit})
    {
        const auto& key = bar.key(tab);
        EXPECT_TRUE(key.isVisible());
        EXPECT_TRUE(key.isEnabled());
        EXPECT_FALSE(key.getBounds().isEmpty());
        EXPECT_EQ(key.getHeight(), barHeight) << "the key row's height";
        EXPECT_TRUE(const_cast<juce::TextButton&>(key).getTooltip().isNotEmpty());
    }
    EXPECT_GT(bar.key(Tab::edit).getX(), bar.key(Tab::play).getRight());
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
    bar.select(Sub::grid);
    bar.select(Tab::play);
    EXPECT_EQ(heard, (std::vector<Effect>{Effect::showPage, Effect::showPage}))
        << "the lit key again and a sub-tab without a page say nothing";
    EXPECT_EQ(bar.model().active(), Tab::play);
}

TEST(TabBar, AClickOnAKeySelectsIt)
{
    TabBar bar;
    paint(bar);
    std::vector<Effect> heard;
    bar.onEffect = [&heard](Effect effect) { heard.push_back(effect); };
    const_cast<juce::TextButton&>(bar.key(Tab::edit)).triggerClick();
    juce::MessageManager::getInstance()->runDispatchLoopUntil(50);
    EXPECT_EQ(bar.model().active(), Tab::edit);
    EXPECT_EQ(heard, std::vector<Effect>{Effect::showPage});
}

// EDIT's sub-tabs moved onto the EDIT page: hidden on PLAY.
TEST(TabBar, TheSubKeysShowOnTheEditPageOnly)
{
    TabBar bar;
    paint(bar);
    for (auto sub : {Sub::stem, Sub::threeD, Sub::grid})
        EXPECT_FALSE(bar.key(sub).isVisible()) << "PLAY has no sub-tabs";
    bar.select(Tab::edit);
    paint(bar);
    for (auto sub : {Sub::stem, Sub::threeD, Sub::grid})
    {
        EXPECT_TRUE(bar.key(sub).isVisible()) << tabs::TabModel::name(sub);
        EXPECT_FALSE(bar.key(sub).getBounds().isEmpty());
        EXPECT_EQ(bar.key(sub).isEnabled(), tabs::TabModel::enabled(sub));
        EXPECT_GT(bar.key(sub).getX(), bar.key(Tab::edit).getRight()) << "right of EDIT";
    }
}

TEST(TabBar, PaintsTheLitKeyApartFromTheOther)
{
    TabBar bar;
    bar.select(Tab::edit);
    const auto image = paint(bar);
    const auto lit = faceOf(image, bar.key(Tab::edit).getBounds());
    const auto other = faceOf(image, bar.key(Tab::play).getBounds());
    EXPECT_LT(distance(lit, palette::outline), 20) << lit.toDisplayString(false);
    EXPECT_LT(distance(other, palette::panel), 20) << other.toDisplayString(false);
}

TEST(TabBar, FitsTheSmallestWindow)
{
    TabBar bar;
    bar.select(Tab::edit);
    bar.setBounds(0, 0, 300, 40);
    for (int i = 0; i < tabs::tabCount; ++i)
        EXPECT_TRUE(bar.getLocalBounds().contains(bar.key(tabs::tabAt(i)).getBounds())) << i;
    EXPECT_TRUE(bar.getLocalBounds().contains(bar.key(Sub::grid).getBounds()));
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

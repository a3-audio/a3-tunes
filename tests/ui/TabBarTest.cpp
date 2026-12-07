// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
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
constexpr int barWidth = 1416, barHeight = 52; // the mockup's tab row at 1440 x 900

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

TEST(TabBar, ShowsEveryKeyWithItsNameAndDimsThePagesThatDoNotExist)
{
    TabBar bar;
    paint(bar);
    for (int i = 0; i < tabs::tabCount; ++i)
    {
        const auto tab = tabs::tabAt(i);
        const auto& key = bar.key(tab);
        EXPECT_EQ(key.getButtonText(), juce::String(tabs::TabModel::name(tab)));
        EXPECT_TRUE(key.isVisible()) << "shown, not hidden: " << tabs::TabModel::name(tab);
        EXPECT_FALSE(key.getBounds().isEmpty()) << tabs::TabModel::name(tab);
        EXPECT_EQ(key.isEnabled(), tabs::TabModel::enabled(tab)) << tabs::TabModel::name(tab);
        EXPECT_TRUE(const_cast<juce::TextButton&>(key).getTooltip().isNotEmpty()) << tabs::TabModel::name(tab);
        if (i > 0)
            EXPECT_GT(key.getX(), bar.key(tabs::tabAt(i - 1)).getRight()) << "in the deck's order";
    }
}

TEST(TabBar, AKeyAsksTheModelAndTheWindowHearsTheEffect)
{
    TabBar bar;
    std::vector<Effect> heard;
    bar.onEffect = [&heard](Effect effect) { heard.push_back(effect); };
    bar.select(Tab::edit);
    bar.select(Tab::edit);
    bar.select(Tab::play);
    bar.select(Tab::tags);
    bar.select(Tab::menu);
    EXPECT_EQ(heard, (std::vector<Effect>{Effect::showPage, Effect::mark, Effect::openMenu}))
        << "the same key twice and a key without a page say nothing";
    EXPECT_EQ(bar.model().active(), Tab::play);
}

TEST(TabBar, AClickOnAKeySelectsIt)
{
    TabBar bar;
    paint(bar);
    std::vector<Effect> heard;
    bar.onEffect = [&heard](Effect effect) { heard.push_back(effect); };
    const_cast<juce::TextButton&>(bar.key(Tab::play)).triggerClick();
    juce::MessageManager::getInstance()->runDispatchLoopUntil(50);
    EXPECT_EQ(bar.model().active(), Tab::play);
    EXPECT_EQ(heard, std::vector<Effect>{Effect::showPage});
}

TEST(TabBar, TheSubKeysShowWithThePlayEditPage)
{
    TabBar bar;
    paint(bar);
    EXPECT_FALSE(bar.key(Sub::threeD).isVisible()) << "the library page has no sub-tabs (mockup)";
    bar.select(Tab::edit);
    paint(bar);
    for (auto sub : {Sub::stem, Sub::threeD, Sub::grid})
    {
        EXPECT_TRUE(bar.key(sub).isVisible()) << tabs::TabModel::name(sub);
        EXPECT_FALSE(bar.key(sub).getBounds().isEmpty());
        EXPECT_EQ(bar.key(sub).isEnabled(), tabs::TabModel::enabled(sub));
        EXPECT_GT(bar.key(sub).getX(), bar.key(Tab::edit).getRight()) << "under EDIT, right of it";
    }
}

TEST(TabBar, PaintsTheLitKeyApartFromTheOthers)
{
    TabBar bar;
    bar.select(Tab::edit);
    const auto image = paint(bar);
    EXPECT_GT(uitest::pixelsUnlike(image, image.getBounds(), palette::background), 500);
    const auto lit = faceOf(image, bar.key(Tab::edit).getBounds());
    const auto other = faceOf(image, bar.key(Tab::browse).getBounds());
    EXPECT_LT(distance(lit, palette::outline), 20) << lit.toDisplayString(false);
    EXPECT_LT(distance(other, palette::panel), 20) << other.toDisplayString(false);
    // The key of the same page (PLAY) is marked as in view: a line under it, none under BROWSE.
    const auto play = bar.key(Tab::play).getBounds(), browse = bar.key(Tab::browse).getBounds();
    const auto under = [](juce::Rectangle<int> key) { return key.withTop(key.getBottom() - 3); };
    const auto textPixels = [&image](juce::Rectangle<int> area) {
        int count = 0;
        for (int y = area.getY(); y < area.getBottom(); ++y)
            for (int x = area.getX(); x < area.getRight(); ++x)
                count += distance(image.getPixelAt(x, y), palette::text) < 40 ? 1 : 0;
        return count;
    };
    EXPECT_GT(textPixels(under(play)), play.getWidth() / 2);
    EXPECT_LT(textPixels(under(browse)), browse.getWidth() / 8);
}

TEST(TabBar, FitsTheSmallestWindow)
{
    TabBar bar;
    bar.select(Tab::edit);
    bar.setBounds(0, 0, 876, 40);
    for (int i = 0; i < tabs::tabCount; ++i)
        EXPECT_TRUE(bar.getLocalBounds().contains(bar.key(tabs::tabAt(i)).getBounds())) << i;
    EXPECT_TRUE(bar.getLocalBounds().contains(bar.key(Sub::grid).getBounds()));
}

// The output pots take the row's right end (OutputLevels): the line saying what the page holds shows
// whole or not at all, never cut to "PLAY + EDIT > 3..." over two lines.
TEST(TabBar, TheHintShowsWholeOrNotAtAll)
{
    TabBar bar;
    bar.select(Tab::play);
    for (const auto width : {barWidth, 1300, 1230, 1150, 1100})
    {
        bar.setSize(width, barHeight);
        const auto& hint = bar.hint();
        if (!hint.isVisible())
            continue;
        const auto needed = juce::GlyphArrangement::getStringWidthInt(hint.getFont(), hint.getText());
        EXPECT_GE(hint.getWidth(), needed + hint.getBorderSize().getLeftAndRight()) << "at " << width;
    }
    bar.setSize(barWidth + 400, barHeight);
    EXPECT_TRUE(bar.hint().isVisible()) << "room enough: it shows";
}

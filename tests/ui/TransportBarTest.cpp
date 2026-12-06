// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "ui/Palette.h"
#include "ui/TransportBar.h"
#include "UiTestImages.h"

#include <gtest/gtest.h>

#include <algorithm>

TEST(TransportBar, ShowsThePositionTheLengthAndTheBar)
{
    TransportBar bar;
    bar.setPosition(83.4567, 390.0, "12.3");
    EXPECT_EQ(bar.positionText(), "1:23.457 / 6:30.000    bar 12.3");
}

TEST(TransportBar, TheModeButtonsAreExclusiveAndReport)
{
    TransportBar bar;
    std::vector<StripMode> asked;
    bar.onMode = [&asked](StripMode mode) { asked.push_back(mode); };
    EXPECT_EQ(bar.shownMode(), StripMode::stems);
    bar.pressMode(StripMode::original);
    EXPECT_EQ(bar.shownMode(), StripMode::original);
    bar.pressMode(StripMode::stems);
    EXPECT_EQ(bar.shownMode(), StripMode::stems);
    EXPECT_EQ(asked, (std::vector<StripMode>{StripMode::original, StripMode::stems}));
    bar.setMode(StripMode::original);
    EXPECT_EQ(asked.size(), 2u) << "setMode shows, it does not ask";
}

TEST(TransportBar, PlayPauseReportsAndShowsTheState)
{
    TransportBar bar;
    int presses = 0;
    bar.onPlayPause = [&presses] { ++presses; };
    bar.pressPlayPause();
    EXPECT_EQ(presses, 1);
    bar.setPlaying(true);
    EXPECT_TRUE(bar.showsPlaying());
}

TEST(TransportBar, Paints)
{
    TransportBar bar;
    bar.setSize(900, 48);
    bar.setPosition(1.0, 2.0, "1.1");
    const auto image = bar.createComponentSnapshot(bar.getLocalBounds());
    EXPECT_GT(uitest::pixelsUnlike(image, image.getBounds(), palette::panel), 200);
}

TEST(TransportBar, ThePreviewModeKeyFlipsFullAndDeckBesideThe3DKey)
{
    TransportBar bar;
    bar.setBounds(0, 0, 1200, 40);
    std::vector<PreviewMode> asked;
    bar.onPreviewMode = [&asked](PreviewMode mode) { asked.push_back(mode); };
    EXPECT_EQ(bar.shownPreviewMode(), PreviewMode::full);
    EXPECT_EQ(bar.previewModeText(), "FULL");
    bar.pressPreviewMode();
    EXPECT_EQ(bar.shownPreviewMode(), PreviewMode::deck);
    EXPECT_EQ(bar.previewModeText(), "DECK");
    bar.pressPreviewMode();
    EXPECT_EQ(asked, (std::vector<PreviewMode>{PreviewMode::deck, PreviewMode::full}));
    bar.setPreviewMode(PreviewMode::deck);
    EXPECT_EQ(asked.size(), 2u) << "setPreviewMode shows, it does not ask";

    const auto threeD = bar.previewArea();
    const auto mode = bar.previewModeArea();
    EXPECT_FALSE(mode.isEmpty());
    EXPECT_EQ(mode.getY(), threeD.getY());
    EXPECT_GE(mode.getX(), threeD.getRight()) << "right of the 3D key";
    EXPECT_LT(mode.getX() - threeD.getRight(), threeD.getWidth()) << "next to it";

    bar.setPreviewEnabled(false);
    EXPECT_FALSE(bar.previewModeEnabled()) << "greyed with the 3D key";
}

// Where the preview is heard is shown, framed, between the position and the 3D key; it is no key
// (the choice is in Settings), and its whole line is the tooltip.
TEST(TransportBar, TheOutputIsShownBesideThe3DKey)
{
    TransportBar bar;
    bar.setSize(1024, 48);
    EXPECT_EQ(bar.outputText(), "PHONES");
    bar.setOutput("SPEAKERS", "Speakers: Default 4.1, 5 outputs on channels 1-5 of the audio device");
    EXPECT_EQ(bar.outputText(), "SPEAKERS");
    const auto area = bar.outputArea();
    ASSERT_FALSE(area.isEmpty());
    EXPECT_LE(area.getRight(), bar.previewArea().getX()) << "left of the 3D key";
    EXPECT_FALSE(area.intersects(bar.previewArea()));
    juce::Label* label = nullptr;
    for (auto* child : bar.getChildren())
        if (auto* l = dynamic_cast<juce::Label*>(child); l != nullptr && l->getBounds() == area)
            label = l;
    ASSERT_NE(label, nullptr);
    EXPECT_TRUE(label->getTooltip().contains("Default 4.1, 5 outputs")) << label->getTooltip();
    EXPECT_TRUE(label->getTooltip().contains("Settings")) << label->getTooltip();
    const auto image = bar.createComponentSnapshot(bar.getLocalBounds());
    EXPECT_GT(uitest::pixelsUnlike(image, area, palette::panel), 0) << "the word and its frame are painted";
}

// LISTEN (the mockup's tile): STEMS, ORIGINAL, 3D and its mode are one group, in that order, that
// the window can hand to the editor's tile and take back; the bar's calls work wherever it sits.
TEST(TransportBar, TheListenKeysAreOneGroupThatCanSitElsewhere)
{
    TransportBar bar;
    bar.setBounds(0, 0, 1200, 40);
    auto& keys = bar.listenKeys();
    ASSERT_EQ(keys.getParentComponent(), &bar);
    std::vector<std::pair<int, juce::String>> faces;
    for (auto* child : keys.getChildren())
        if (auto* b = dynamic_cast<juce::Button*>(child))
            faces.emplace_back(b->getX(), b->getButtonText());
    std::sort(faces.begin(), faces.end());
    ASSERT_EQ(faces.size(), 4u);
    EXPECT_EQ(faces[0].second, "STEMS");
    EXPECT_EQ(faces[1].second, "ORIGINAL");
    EXPECT_EQ(faces[2].second, "3D");
    EXPECT_EQ(faces[3].second, "FULL");
    for (auto* child : keys.getChildren())
        if (auto* b = dynamic_cast<juce::TextButton*>(child))
            EXPECT_TRUE(b->getTooltip().isNotEmpty()) << b->getButtonText();
    const auto positionWith = bar.getChildren().size();

    juce::Component tile;
    tile.setBounds(0, 0, 400, 40);
    tile.addAndMakeVisible(keys);
    EXPECT_EQ(keys.getParentComponent(), &tile);
    EXPECT_EQ(bar.getChildren().size(), positionWith - 1);
    std::vector<StripMode> asked;
    bar.onMode = [&asked](StripMode mode) { asked.push_back(mode); };
    bar.pressMode(StripMode::original);
    EXPECT_EQ(bar.shownMode(), StripMode::original);
    EXPECT_EQ(asked.size(), 1u);

    bar.keepListenKeys();
    EXPECT_EQ(keys.getParentComponent(), &bar);
    EXPECT_TRUE(keys.isVisible());
    EXPECT_FALSE(keys.getBounds().isEmpty());
    EXPECT_LE(bar.outputArea().getRight(), bar.previewArea().getX());
}

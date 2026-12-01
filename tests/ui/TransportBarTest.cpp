// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "ui/Palette.h"
#include "ui/TransportBar.h"
#include "UiTestImages.h"

#include <gtest/gtest.h>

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

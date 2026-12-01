// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
// The original-only bar alone: its four modes, its key, and its layout at the window sizes the
// layout rules are checked at.
#include "ui/OriginalOnlyBar.h"
#include "UiTestImages.h"

#include <gtest/gtest.h>

namespace
{
// The bar's row in the main window: 1.4 lines of 1.7 font heights.
int barHeight()
{
    return juce::roundToInt((float)juce::roundToInt(juce::FontOptions().getHeight() * 1.7f) * 1.4f);
}

const std::vector<juce::Point<int>> windowSizes{{648, 594}, {1280, 800}, {1920, 1080}, {480, 700}};

std::vector<juce::Rectangle<int>> visibleParts(OriginalOnlyBar& bar)
{
    std::vector<juce::Rectangle<int>> parts;
    for (auto* child : bar.getChildren())
        if (child->isVisible() && !child->getBounds().isEmpty())
            parts.push_back(child->getBounds());
    return parts;
}

void expectLaidOutWell(OriginalOnlyBar& bar, const juce::String& what)
{
    const auto parts = visibleParts(bar);
    for (size_t i = 0; i < parts.size(); ++i)
    {
        EXPECT_TRUE(bar.getLocalBounds().contains(parts[i])) << what << " part " << i;
        for (size_t j = i + 1; j < parts.size(); ++j)
            EXPECT_FALSE(parts[i].intersects(parts[j])) << what << " parts " << i << " and " << j << " overlap";
    }
    const auto height = (float)bar.getHeight();
    EXPECT_GE((float)bar.keyBounds().getHeight(), height * 0.6f) << what;
    EXPECT_LE((float)bar.keyBounds().getHeight(), height * 0.8f) << what;
    EXPECT_EQ(bar.messageBounds().getHeight(), bar.keyBounds().getHeight()) << what;
    EXPECT_GE(bar.keyBounds().getWidth(), bar.keyWidthNeeded()) << what << ": the key's text fits";
    EXPECT_GE(bar.messageBounds().getWidth(), bar.getWidth() / 4) << what << ": the message keeps room";
    // The content width cap: a wide window does not stretch the hint or the progress bar.
    EXPECT_LE(bar.hintBounds().getWidth(), bar.getHeight() * 16) << what;
    EXPECT_LE(bar.progressBounds().getWidth(), bar.getHeight() * 8) << what;
}
} // namespace

TEST(OriginalOnlyBar, ReadyOffersTheKey)
{
    OriginalOnlyBar bar;
    bar.showReady("Original only: separate the stems to edit events.", "about 54 GPU s, no price set, estimate");
    EXPECT_EQ(bar.mode(), OriginalOnlyBar::Mode::ready);
    EXPECT_TRUE(bar.separateEnabled());
    EXPECT_EQ(bar.separateText(), "Separate stems...");
    EXPECT_EQ(bar.separateHint(), "about 54 GPU s, no price set, estimate");
    EXPECT_FALSE(bar.progressShown());
    int separated = 0, cancelled = 0;
    bar.onSeparate = [&] { ++separated; };
    bar.onCancel = [&] { ++cancelled; };
    bar.pressSeparate();
    EXPECT_EQ(separated, 1);
    EXPECT_EQ(cancelled, 0);
}

TEST(OriginalOnlyBar, UnavailableIsGreyAndSaysWhy)
{
    OriginalOnlyBar bar;
    bar.showUnavailable("Original only.", "not separable: longer than 20 min");
    EXPECT_FALSE(bar.separateEnabled());
    EXPECT_EQ(bar.separateHint(), "not separable: longer than 20 min");
    EXPECT_EQ(bar.separateTooltip(), "not separable: longer than 20 min");
    bool called = false;
    bar.onSeparate = [&] { called = true; };
    bar.pressSeparate();
    EXPECT_FALSE(called);
}

TEST(OriginalOnlyBar, RunningShowsProgressAndCancel)
{
    OriginalOnlyBar bar;
    bar.setSize(1280, barHeight());
    bar.showRunning("Separating Song.flac: waiting for a GPU", "0:42");
    EXPECT_EQ(bar.mode(), OriginalOnlyBar::Mode::running);
    EXPECT_TRUE(bar.progressShown());
    EXPECT_EQ(bar.separateText(), "Cancel");
    EXPECT_TRUE(bar.separateEnabled());
    EXPECT_EQ(bar.separateHint(), "0:42");
    int separated = 0, cancelled = 0;
    bar.onSeparate = [&] { ++separated; };
    bar.onCancel = [&] { ++cancelled; };
    bar.pressSeparate();
    EXPECT_EQ(cancelled, 1);
    EXPECT_EQ(separated, 0);
}

TEST(OriginalOnlyBar, FailedSaysWhyAndOffersTheKeyAgain)
{
    OriginalOnlyBar bar;
    bar.showRunning("Separating", "0:01");
    bar.showFailed("The server rejected the token: ...", "Try again after fixing it in Settings", true);
    EXPECT_EQ(bar.mode(), OriginalOnlyBar::Mode::failed);
    EXPECT_FALSE(bar.progressShown());
    EXPECT_EQ(bar.separateText(), "Separate stems...");
    EXPECT_TRUE(bar.separateEnabled());
    bar.showFailed("Failed", "not separable", false);
    EXPECT_FALSE(bar.separateEnabled());
}

TEST(OriginalOnlyBar, LayoutFollowsTheRowAtEveryWindowSize)
{
    for (const auto& size : windowSizes)
    {
        OriginalOnlyBar bar;
        bar.setSize(size.x, barHeight());
        const auto what = juce::String(size.x) + "x" + juce::String(size.y);
        bar.showReady("Original only: separate the stems to edit events.", "about 54 GPU s, no price set, estimate");
        expectLaidOutWell(bar, what + " ready");
        bar.showRunning("Separating Song.flac: waiting for a GPU", "12:05");
        expectLaidOutWell(bar, what + " running");
        EXPECT_FALSE(bar.progressBounds().isEmpty()) << what;
        bar.showFailed("No answer from the server: is it running, and is the address right?", "", true);
        expectLaidOutWell(bar, what + " failed");
    }
}

// A 4K-wide window: the hint and the progress bar stop at their caps, the message takes the rest.
TEST(OriginalOnlyBar, AVeryWideWindowDoesNotStretchTheHintOrTheProgressBar)
{
    OriginalOnlyBar bar;
    bar.setSize(3840, barHeight());
    bar.showRunning("Separating Song.flac: waiting for a GPU", "12:05");
    expectLaidOutWell(bar, "3840 running");
    EXPECT_LT(bar.hintBounds().getWidth(), juce::roundToInt(3840 * 0.2f));
    EXPECT_LT(bar.progressBounds().getWidth(), juce::roundToInt(3840 * 0.1f));
}

TEST(OriginalOnlyBar, ATallerRowMakesEveryPartTaller)
{
    OriginalOnlyBar bar;
    bar.setSize(1280, barHeight());
    bar.showReady("Original only.", "hint");
    const auto small = bar.keyBounds().getHeight();
    bar.setSize(1280, barHeight() * 2);
    EXPECT_GT(bar.keyBounds().getHeight(), small * 3 / 2);
}

TEST(OriginalOnlyBar, RunningPaintsItsProgressBar)
{
    OriginalOnlyBar bar;
    bar.setSize(1280, barHeight());
    bar.showRunning("Separating Song.flac: uploading the track", "0:03");
    const auto image = bar.createComponentSnapshot(bar.getLocalBounds());
    EXPECT_GT(uitest::distinctColours(image, bar.progressBounds()), 1) << "the progress bar draws something";
}

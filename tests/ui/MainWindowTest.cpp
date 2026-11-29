// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "ui/MainWindow.h"
#include "UiTestImages.h"

#include <gtest/gtest.h>

TEST(MainWindow, OpensAndPaintsANonBlankFrame)
{
    MainWindow window(juce::File::getSpecialLocation(juce::File::tempDirectory));
    auto* content = window.getContentComponent();
    ASSERT_NE(content, nullptr);
    ASSERT_FALSE(content->getLocalBounds().isEmpty());

    const auto frame = content->createComponentSnapshot(content->getLocalBounds());
    EXPECT_GT(uitest::distinctColours(frame), 1);
}

TEST(MainWindow, ClosingItDoesNotCrash)
{
    auto window = std::make_unique<MainWindow>(juce::File::getSpecialLocation(juce::File::tempDirectory));
    bool asked = false;
    window->onCloseRequested = [&asked] { asked = true; };
    window->closeButtonPressed();
    EXPECT_TRUE(asked);
    window.reset();
}

// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "ui/LibraryDivider.h"
#include "ui/Palette.h"
#include "UiTestImages.h"

#include <gtest/gtest.h>

// A drag says where the divider's top goes, in the parent's coordinates, from where it was grabbed.
TEST(LibraryDivider, ADragReportsTheNewTop)
{
    juce::Component parent;
    parent.setSize(1920, 1054);
    LibraryDivider divider;
    parent.addAndMakeVisible(divider);
    divider.setBounds(8, 680, 1904, 8);
    std::vector<int> tops;
    divider.onDrag = [&tops](int top) { tops.push_back(top); };
    auto mouse = juce::Desktop::getInstance().getMainMouseSource();
    const juce::MouseEvent down(mouse, {960.0f, 3.0f}, {}, juce::MouseInputSource::defaultPressure, 0.0f, 0.0f, 0.0f,
                                0.0f, &divider, &divider, juce::Time::getCurrentTime(), {960.0f, 3.0f},
                                juce::Time::getCurrentTime(), 1, false);
    divider.mouseDown(down);
    const juce::MouseEvent drag(mouse, {960.0f, -97.0f}, {}, juce::MouseInputSource::defaultPressure, 0.0f, 0.0f, 0.0f,
                                0.0f, &divider, &divider, juce::Time::getCurrentTime(), {960.0f, 3.0f},
                                juce::Time::getCurrentTime(), 1, false);
    divider.mouseDrag(drag);
    EXPECT_EQ(tops, std::vector<int>{580}) << "100 up from where it was";
    EXPECT_EQ(divider.getMouseCursor(), juce::MouseCursor(juce::MouseCursor::UpDownResizeCursor));
}

TEST(LibraryDivider, PaintsAGripInTheMiddle)
{
    LibraryDivider divider;
    divider.setSize(1904, 8);
    const auto grip = divider.gripArea();
    EXPECT_EQ(grip.getCentre(), divider.getLocalBounds().getCentre());
    EXPECT_NEAR(grip.getWidth(), 120, 4) << "the mockup's";
    const auto image = divider.createComponentSnapshot(divider.getLocalBounds(), false, 1.0f);
    EXPECT_GT(uitest::pixelsUnlike(image, grip, juce::Colours::transparentBlack), grip.getWidth());
    EXPECT_EQ(uitest::pixelsUnlike(image, {0, 0, 200, 8}, juce::Colours::transparentBlack), 0) << "the rest is the gap";
}

TEST(LibraryDivider, ADoubleClickAsksForTheStartBack)
{
    LibraryDivider divider;
    int resets = 0;
    divider.onReset = [&resets] { ++resets; };
    divider.setSize(400, 8);
    auto mouse = juce::Desktop::getInstance().getMainMouseSource();
    divider.mouseDoubleClick(juce::MouseEvent(mouse, {200.0f, 4.0f}, {}, juce::MouseInputSource::defaultPressure, 0.0f,
                                              0.0f, 0.0f, 0.0f, &divider, &divider, juce::Time::getCurrentTime(),
                                              {200.0f, 4.0f}, juce::Time::getCurrentTime(), 2, false));
    EXPECT_EQ(resets, 1);
}

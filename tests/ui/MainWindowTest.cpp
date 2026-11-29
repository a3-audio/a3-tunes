// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "ui/MainWindow.h"
#include "ui/WaveformStrip.h"
#include "TinyA3mkv.h"
#include "UiTestImages.h"

#include <gtest/gtest.h>

namespace
{
juce::File indexIn(const tiny::TempDir& temp)
{
    return temp.dir.getChildFile("state/library.json");
}
} // namespace

TEST(MainWindow, OpensAndPaintsANonBlankFrame)
{
    tiny::TempDir temp;
    MainWindow window(temp.dir, indexIn(temp));
    auto* content = window.getContentComponent();
    ASSERT_NE(content, nullptr);
    ASSERT_FALSE(content->getLocalBounds().isEmpty());

    const auto frame = content->createComponentSnapshot(content->getLocalBounds());
    EXPECT_GT(uitest::distinctColours(frame), 1);
}

TEST(MainWindow, ClosingItDoesNotCrash)
{
    tiny::TempDir temp;
    auto window = std::make_unique<MainWindow>(temp.dir, indexIn(temp));
    bool asked = false;
    window->onCloseRequested = [&asked] { asked = true; };
    window->closeButtonPressed();
    EXPECT_TRUE(asked);
    window.reset();
}

TEST(MainWindow, ShowingATrackPutsItInTheStrip)
{
    tiny::TempDir temp;
    const auto loaded = loadTrack(tiny::write(temp.dir, "shown"));
    ASSERT_NE(loaded.track, nullptr) << loaded.error;

    MainWindow window(temp.dir, indexIn(temp));
    window.showTrack(loaded.track);
    EXPECT_TRUE(window.strip().isVisible());
    EXPECT_EQ(window.strip().rowCount(), 4);
    EXPECT_FALSE(window.strip().getBounds().isEmpty());
}

TEST(MainWindow, ACorruptIndexIsKeptAndNamedInTheStatusLine)
{
    tiny::TempDir temp;
    const auto index = indexIn(temp);
    index.getParentDirectory().createDirectory();
    ASSERT_TRUE(index.replaceWithText("{ not json"));
    {
        MainWindow window(temp.dir, index);
        EXPECT_TRUE(window.status().contains("library.json")) << window.status();
    }
    EXPECT_EQ(index.loadFileAsString(), "{ not json") << "a corrupt index is not overwritten";
}

// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
// The window as the user meets it: the library lists the files, a double click opens one, the
// strip shows it, Play moves the position. No audio device: the test drives the engine. The window
// stays off the desktop (see MainWindow.h).
#include "ui/EditorSession.h"
#include "ui/LibraryList.h"
#include "ui/MainWindow.h"
#include "ui/TransportBar.h"
#include "ui/WaveformStrip.h"
#include "MessagePump.h"
#include "TinyA3mkv.h"
#include "UiTestImages.h"

#include <gtest/gtest.h>

namespace
{
struct Library
{
    tiny::TempDir temp;
    juce::File music = temp.dir.getChildFile("music");
    juce::File index = temp.dir.getChildFile("state/library.json");
    juce::File first, second;

    Library()
    {
        music.createDirectory();
        tiny::Spec a;
        a.title = "Alpha";
        first = tiny::write(music, "alpha", a);
        tiny::Spec b;
        b.title = "Beta";
        b.waveform = false;
        second = tiny::write(music, "beta", b);
    }
};

void render(PlaybackEngine& engine, int blocks)
{
    juce::AudioBuffer<float> buffer(2, 512);
    for (int i = 0; i < blocks; ++i)
        engine.getNextAudioBlock(juce::AudioSourceChannelInfo(buffer));
}

bool scanned(MainWindow& window, int rows)
{
    return uitest::pumpUntil([&] { return !window.scanning() && window.library().rowCount() == rows; }, 10000);
}
} // namespace

TEST(MainWindowFlow, DoubleClickOpensATrackAndPlayMovesThePosition)
{
    Library library;
    MainWindow window(library.music, library.index);
    ASSERT_TRUE(scanned(window, 2)) << window.status();
    EXPECT_TRUE(library.index.existsAsFile()) << "the index is written where --index says";

    window.library().sortBy(LibraryList::title, true);
    ASSERT_EQ(window.library().textAt(0, LibraryList::title), "Alpha");
    window.library().openRow(0);
    ASSERT_TRUE(uitest::pumpUntil([&] { return window.session().track() != nullptr && !window.session().loading(); }));
    EXPECT_EQ(window.session().track()->file, library.first);
    EXPECT_EQ(window.strip().rowCount(), 4);
    window.refreshTransport();
    EXPECT_TRUE(window.transport().positionText().contains("/ 0:02.000")) << window.transport().positionText();

    window.transport().pressPlayPause();
    EXPECT_TRUE(window.session().engine().playing());
    render(window.session().engine(), 10);
    EXPECT_EQ(window.session().engine().positionFrames(), 5120);
    window.refreshTransport();
    EXPECT_TRUE(window.transport().showsPlaying());
    EXPECT_TRUE(window.transport().positionText().startsWith("0:00.116")) << window.transport().positionText();

    EXPECT_TRUE(window.keyPressedInContent(juce::KeyPress(juce::KeyPress::spaceKey)));
    EXPECT_FALSE(window.session().engine().playing()) << "Space pauses";
    EXPECT_TRUE(window.keyPressedInContent(juce::KeyPress(juce::KeyPress::spaceKey)));
    EXPECT_TRUE(window.session().engine().playing()) << "and plays";

    auto* content = window.getContentComponent();
    const auto frame = content->createComponentSnapshot(content->getLocalBounds());
    EXPECT_GT(uitest::pixelsUnlike(frame, window.strip().getBoundsInParent(), juce::Colour(0xff121315)), 100)
        << "the strip paints the track";
}

TEST(MainWindowFlow, AFileWithoutWaveformDrawsOneComputedInMemory)
{
    Library library;
    MainWindow window(library.music, library.index);
    ASSERT_TRUE(scanned(window, 2)) << window.status();
    window.library().sortBy(LibraryList::title, true);
    window.library().openRow(1);
    ASSERT_TRUE(uitest::pumpUntil([&] { return window.session().track() != nullptr && !window.session().loading(); }));
    EXPECT_EQ(window.session().track()->file, library.second);
    EXPECT_TRUE(window.strip().notice().isEmpty()) << window.strip().notice();
    EXPECT_FALSE(a3t::readWaveform(library.second).has_value()) << "nothing was written to the file";
}

TEST(MainWindowFlow, TheModeButtonsSwitchTheStripAndTheSources)
{
    Library library;
    MainWindow window(library.music, library.index);
    ASSERT_TRUE(scanned(window, 2)) << window.status();
    window.library().sortBy(LibraryList::title, true);
    window.library().openRow(0);
    ASSERT_TRUE(uitest::pumpUntil([&] { return window.session().track() != nullptr && !window.session().loading(); }));

    window.transport().pressMode(StripMode::original);
    EXPECT_EQ(window.strip().rowCount(), 1) << "the strip switches at once";
    ASSERT_TRUE(uitest::pumpUntil([&] { return window.session().playingMode() == StripMode::original; }));
    EXPECT_EQ(window.session().engine().sourceCount(), 1);
}

TEST(MainWindowFlow, AddingTracksToANewPlaylistWritesAnM3u8)
{
    Library library;
    MainWindow window(library.music, library.index);
    ASSERT_TRUE(scanned(window, 2)) << window.status();
    ASSERT_NE(window.library().onNewPlaylist, nullptr);
    window.library().onNewPlaylist();
    juce::SparseSet<int> rows;
    rows.addRange({0, 2});
    window.library().dropTracks(0, window.library().dragDescription(rows));

    const auto file = LibraryIndex::playlistFolder(library.index).getChildFile("Playlist 1.m3u8");
    ASSERT_TRUE(file.existsAsFile());
    juce::String error;
    const auto playlist = readPlaylist(file, error);
    ASSERT_TRUE(playlist.has_value()) << error;
    EXPECT_EQ(playlist->entries.size(), 2u);
    window.library().showPlaylist(0);
    EXPECT_EQ(window.library().rowCount(), 2);
}

TEST(MainWindowFlow, ClosingWhileLoadingIsSafe)
{
    Library library;
    for (int delayMs : {0, 20})
    {
        auto window = std::make_unique<MainWindow>(library.music, library.index);
        window->openFile(library.second);
        juce::Thread::sleep(delayMs);
        window.reset();
        uitest::pumpFor(30);
    }
    SUCCEED();
}

TEST(MainWindowFlow, ARefusedFileShowsItsReasonInTheStatusLine)
{
    Library library;
    const auto junk = library.music.getChildFile("junk.a3mkv");
    junk.replaceWithText("not matroska");
    MainWindow window(library.music, library.index);
    window.openFile(junk);
    ASSERT_TRUE(uitest::pumpUntil([&] { return !window.session().loading(); }));
    uitest::pumpFor(20);
    EXPECT_TRUE(window.status().containsIgnoreCase("junk.a3mkv")) << window.status();
    EXPECT_EQ(window.session().track(), nullptr);
}

TEST(MainWindowFlow, AnAudioDeviceProblemStaysWhenATrackOpens)
{
    Library library;
    MainWindow window(library.music, library.index);
    window.showDeviceProblem("Audio device: none");
    window.openFile(library.first);
    ASSERT_TRUE(uitest::pumpUntil([&] { return window.session().track() != nullptr && !window.session().loading(); }));
    uitest::pumpFor(20);
    EXPECT_TRUE(window.status().contains("Audio device: none")) << window.status();
    EXPECT_TRUE(window.status().contains("Ready")) << window.status();
}

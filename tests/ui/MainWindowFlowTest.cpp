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
#include "EventDocument.h"
#include "EventPanel.h"
#include "ui/ShotKeys.h"
#include "DeckPlay.h"
#include "MessagePump.h"
#include "TestAudio.h"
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

void render(EditorSession& session, int blocks)
{
    deckplay::render(session, blocks);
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
    EXPECT_TRUE(window.session().transport().playing());
    render(window.session(), 10);
    // The deck reports where its resampler has read to: a few frames past what was heard.
    EXPECT_NEAR((double)window.session().transport().positionFrames(), 5120, 4);
    window.refreshTransport();
    EXPECT_TRUE(window.transport().showsPlaying());
    EXPECT_TRUE(window.transport().positionText().startsWith("0:00.116")) << window.transport().positionText();

    EXPECT_TRUE(window.keyPressedInContent(juce::KeyPress(juce::KeyPress::spaceKey)));
    EXPECT_FALSE(window.session().transport().playing()) << "Space pauses";
    EXPECT_TRUE(window.keyPressedInContent(juce::KeyPress(juce::KeyPress::spaceKey)));
    EXPECT_TRUE(window.session().transport().playing()) << "and plays";

    auto* content = window.getContentComponent();
    const auto frame = content->createComponentSnapshot(content->getLocalBounds());
    EXPECT_GT(uitest::pixelsUnlike(frame, window.strip().getBoundsInParent(), juce::Colour(0xff121315)), 100)
        << "the strip paints the track";
}

TEST(MainWindowFlow, AFileWithoutWaveformDrawsOneAndStoresItInTheFile)
{
    Library library;
    MainWindow window(library.music, library.index);
    ASSERT_TRUE(scanned(window, 2)) << window.status();
    window.library().sortBy(LibraryList::title, true);
    window.library().openRow(1);
    ASSERT_TRUE(uitest::pumpUntil([&] { return window.session().track() != nullptr && !window.session().loading(); }));
    EXPECT_EQ(window.session().track()->file, library.second);
    EXPECT_TRUE(window.strip().notice().isEmpty()) << window.strip().notice();
    EXPECT_TRUE(a3t::readWaveform(library.second).has_value()) << "the load stored the waveform it computed";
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
    EXPECT_EQ(window.session().transport().sourceCount(), 1);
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
    EXPECT_FALSE(window.status().contains("Ready")) << "the status line reports actions, never the loaded file";
}

namespace
{
juce::File plainFlac(const juce::File& dir)
{
    testaudio::Format format;
    format.bits = 16;
    const auto file = dir.getChildFile("plain.flac");
    EXPECT_TRUE(testaudio::writeSine(file, 0.25, 0.3f, format));
    return file;
}

bool opened(MainWindow& window)
{
    return uitest::pumpUntil([&] { return window.session().track() != nullptr && !window.session().loading(); });
}
} // namespace

TEST(MainWindowFlow, APlainFileOpensOriginalOnlyAndReadOnly)
{
    Library library;
    const auto file = plainFlac(library.temp.dir);
    juce::MemoryBlock before;
    file.loadFileAsData(before);
    const auto stamp = stampOf(file);

    MainWindow window(library.music, library.index);
    ASSERT_TRUE(scanned(window, 2)) << window.status();
    window.openFile(file);
    ASSERT_TRUE(opened(window)) << window.status();
    EXPECT_TRUE(window.status().contains("Original only")) << window.status();
    EXPECT_EQ(window.strip().rowCount(), 1);
    EXPECT_EQ(window.transport().shownMode(), StripMode::original);
    EXPECT_FALSE(window.transport().stemsAvailable());
    window.refreshTransport();
    EXPECT_FALSE(window.transport().previewEnabled());
    EXPECT_FALSE(window.shotKeys().isEnabled());
    EXPECT_FALSE(window.eventPanel().canAdd());

    // Ctrl+S, Ctrl+R and the shot keys are taken and do nothing but say so.
    EXPECT_TRUE(window.keyPressedInContent(juce::KeyPress('s', juce::ModifierKeys::commandModifier, 0)));
    EXPECT_TRUE(window.status().contains("read-only")) << window.status();
    EXPECT_FALSE(window.saveEdits());
    EXPECT_FALSE(window.keyPressedInContent(juce::KeyPress('r', juce::ModifierKeys::commandModifier, 0)))
        << "no Ctrl+R: 3D is armed whenever the 3D editor is shown";
    EXPECT_FALSE(window.eventPanel().recArmed()) << "never on a read-only track";
    window.showStatus({});
    EXPECT_TRUE(window.keyPressedInContent(juce::KeyPress('o', 0, 'o')));
    EXPECT_TRUE(window.status().contains("read-only")) << window.status();
    ASSERT_NE(window.document(), nullptr);
    EXPECT_TRUE(window.document()->events().empty());
    EXPECT_FALSE(window.hasUnsavedEdits());

    window.transport().pressPlayPause();
    EXPECT_TRUE(window.session().transport().playing()) << "it plays";
    render(window.session(), 4);
    EXPECT_GT(window.session().transport().positionFrames(), 0);

    juce::MemoryBlock after;
    file.loadFileAsData(after);
    EXPECT_EQ(before, after) << "nothing was written to the file";
    EXPECT_EQ(stampOf(file), stamp);
    EXPECT_EQ(file.getParentDirectory().findChildFiles(juce::File::findFiles, false).size(), 1)
        << "no sidecar or temp file beside it";
}

TEST(MainWindowFlow, OpeningAnA3mkvAfterAPlainFileGivesTheStemsBack)
{
    Library library;
    MainWindow window(library.music, library.index);
    ASSERT_TRUE(scanned(window, 2)) << window.status();
    window.openFile(plainFlac(library.temp.dir));
    ASSERT_TRUE(opened(window));
    window.openFile(library.first);
    ASSERT_TRUE(uitest::pumpUntil([&] { return window.session().track()->file == library.first && !window.session().loading(); }));
    EXPECT_TRUE(window.transport().stemsAvailable());
    EXPECT_EQ(window.strip().rowCount(), 4);
    EXPECT_TRUE(window.shotKeys().isEnabled());
    EXPECT_FALSE(window.status().contains("Original only")) << window.status();
}

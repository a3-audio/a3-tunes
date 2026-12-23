// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
// Files dropped on the window. JUCE cannot synthesise a drag from a file manager, so the test does
// what the window's peer does with one: it finds the FileDragAndDropTarget above the component under
// the mouse, asks it, enters, drops. The window stays off the desktop (see MainWindow.h).
#include "ui/EditorSession.h"
#include "ui/LibraryList.h"
#include "ui/MainWindow.h"
#include "ui/ShiftKey.h"
#include "ui/OriginalOnlyBar.h"
#include "ui/Palette.h"
#include "ui/SeparationQueue.h"
#include "ui/SettingsWindow.h"
#include "ui/TransportBar.h"
#include "ui/WaveformStrip.h"
#include "EventPanel.h"
#include "SphereView.h"
#include "DeckPlay.h"
#include "MessagePump.h"
#include "TestAudio.h"
#include "TinyA3mkv.h"
#include "UiTestImages.h"

#include <gtest/gtest.h>

extern "C"
{
#include <libavutil/mem.h>
#include <libavutil/sha.h>
}

namespace
{

struct Library
{
    tiny::TempDir temp;
    juce::File music = temp.dir.getChildFile("music");
    juce::File drops = temp.dir.getChildFile("drops");
    juce::File index = temp.dir.getChildFile("state/library.json");
    juce::File first;

    Library()
    {
        music.createDirectory();
        drops.createDirectory();
        tiny::Spec a;
        a.title = "Alpha";
        first = tiny::write(music, "alpha", a);
    }

    juce::File audio(const juce::String& name, double rate = 44100.0) const
    {
        testaudio::Format format;
        format.bits = 16;
        format.sampleRate = rate;
        format.flac = name.endsWithIgnoreCase(".flac");
        format.aiff = name.endsWithIgnoreCase(".aiff");
        const auto file = drops.getChildFile(name);
        EXPECT_TRUE(testaudio::writeSine(file, 0.25, 0.3f, format)) << name;
        return file;
    }

    juce::File text(const juce::String& name) const
    {
        const auto file = drops.getChildFile(name);
        EXPECT_TRUE(file.replaceWithText("not audio"));
        return file;
    }
};

// What JUCE's peer looks for above the component under the mouse.
juce::FileDragAndDropTarget* dropTargetAbove(juce::Component& component)
{
    for (auto* c = &component; c != nullptr; c = c->getParentComponent())
        if (auto* target = dynamic_cast<juce::FileDragAndDropTarget*>(c))
            return target;
    return nullptr;
}

juce::StringArray pathsOf(std::initializer_list<juce::File> files)
{
    juce::StringArray paths;
    for (const auto& file : files)
        paths.add(file.getFullPathName());
    return paths;
}

// A drag from a file manager over `over`, released there. False when nothing takes it.
bool dropOn(juce::Component& over, const juce::StringArray& paths)
{
    auto* target = dropTargetAbove(over);
    if (target == nullptr || !target->isInterestedInFileDrag(paths))
        return false;
    target->fileDragEnter(paths, 10, 10);
    target->fileDragMove(paths, 12, 12);
    target->filesDropped(paths, 12, 12);
    return true;
}

bool shows(MainWindow& window, const juce::File& file)
{
    return uitest::pumpUntil([&] {
        const auto track = window.session().track();
        return track != nullptr && track->file == file && !window.session().loading();
    });
}

std::string sha256Of(const juce::File& file)
{
    juce::MemoryBlock bytes;
    EXPECT_TRUE(file.loadFileAsData(bytes));
    auto* sha = av_sha_alloc();
    av_sha_init(sha, 256);
    av_sha_update(sha, static_cast<const uint8_t*>(bytes.getData()), (unsigned int)bytes.getSize());
    uint8_t digest[32] = {};
    av_sha_final(sha, digest);
    av_free(sha);
    return juce::String::toHexString(digest, (int)sizeof(digest), 0).toStdString();
}

juce::Image snapshotOf(MainWindow& window)
{
    auto* content = window.getContentComponent();
    return content->createComponentSnapshot(content->getLocalBounds());
}

// Pixels in `area` within a rounding step of `colour`.
int pixelsLike(const juce::Image& image, juce::Rectangle<int> area, juce::Colour colour)
{
    return area.getWidth() * area.getHeight() - uitest::pixelsUnlike(image, area, colour);
}

// The content's left edge below the transport: the library and the strip, never orange by themselves.
juce::Rectangle<int> leftEdge(MainWindow& window)
{
    const auto bounds = window.getContentComponent()->getLocalBounds();
    return bounds.withWidth(3).withTrimmedTop(bounds.getHeight() / 3).withTrimmedBottom(bounds.getHeight() / 4);
}
} // namespace

TEST(Drop, TheWholeWindowTakesFiles)
{
    Library library;
    MainWindow window(library.music, library.index);
    auto* target = dropTargetAbove(window.library());
    ASSERT_NE(target, nullptr) << "the library list is part of the drop area";
    for (juce::Component* part : std::initializer_list<juce::Component*>{
             &window.strip(), &window.transport(), &window.eventPanel(), &window.viewer(SphereView::View::top), &window.originalOnlyBar()})
        EXPECT_EQ(dropTargetAbove(*part), target);
    EXPECT_TRUE(target->isInterestedInFileDrag(pathsOf({library.text("notes.txt")})))
        << "a file it refuses is taken, so the refusal can say why";
    EXPECT_FALSE(target->isInterestedInFileDrag({}));
}

TEST(Drop, WavAiffAndFlacOpenAsOriginalOnly)
{
    Library library;
    MainWindow window(library.music, library.index);
    for (const auto& file : {library.audio("a.wav"), library.audio("b.aiff"), library.audio("c.flac")})
    {
        ASSERT_TRUE(dropOn(window.library(), pathsOf({file}))) << file.getFileName();
        ASSERT_TRUE(shows(window, file)) << window.status();
        uitest::pumpFor(20);
        EXPECT_TRUE(window.session().track()->originalOnly()) << file.getFileName();
        EXPECT_TRUE(window.status().contains("Original only")) << window.status();
        EXPECT_EQ(window.strip().rowCount(), 1);
        EXPECT_FALSE(window.eventPanel().canAdd()) << "read-only";
        EXPECT_TRUE(window.originalOnlyBar().isVisible()) << file.getFileName();
        EXPECT_TRUE(window.originalOnlyBar().text().startsWith("Original only")) << window.originalOnlyBar().text();
    }
}

TEST(Drop, SeparateStemsIsLiveAndRefusesWithoutAServer)
{
    Library library;
    MainWindow window(library.music, library.index);
    const auto file = library.audio("song.flac");
    ASSERT_TRUE(dropOn(window.strip(), pathsOf({file})));
    ASSERT_TRUE(shows(window, file)) << window.status();

    auto& bar = window.originalOnlyBar();
    ASSERT_TRUE(bar.isVisible());
    EXPECT_EQ(bar.separateText(), "Separate stems...");
    EXPECT_TRUE(bar.separateEnabled());
    bool asked = false;
    window.askNotice = [&asked](const juce::String&, std::function<void(bool)>) { asked = true; };
    bar.pressSeparate();
    EXPECT_FALSE(asked) << "no server set: refused before the notice";
    EXPECT_FALSE(window.separation().busy());
    EXPECT_EQ(bar.mode(), OriginalOnlyBar::Mode::failed);
    EXPECT_TRUE(bar.text().contains("no separation server")) << bar.text();
    EXPECT_EQ(window.session().track()->file, file);
}

TEST(Drop, AnA3mkvOpensAsTheLibraryOpensIt)
{
    Library library;
    MainWindow window(library.music, library.index);
    ASSERT_TRUE(dropOn(window.library(), pathsOf({library.first})));
    ASSERT_TRUE(shows(window, library.first)) << window.status();
    EXPECT_FALSE(window.session().track()->originalOnly());
    EXPECT_EQ(window.strip().rowCount(), 4);
    EXPECT_FALSE(window.originalOnlyBar().isVisible());
    EXPECT_FALSE(window.status().contains("Ready")) << "the status line reports actions, not the loaded file";
}

TEST(Drop, ATextFileIsRefusedAndTheShownTrackStays)
{
    Library library;
    MainWindow window(library.music, library.index);
    window.openFile(library.first);
    ASSERT_TRUE(shows(window, library.first));
    const auto shown = window.session().track();

    ASSERT_TRUE(dropOn(window.library(), pathsOf({library.text("notes.txt")})));
    EXPECT_FALSE(window.session().loading()) << "no load is even started";
    EXPECT_FALSE(window.status().contains("Opening")) << window.status();
    uitest::pumpFor(50);
    EXPECT_FALSE(window.session().loading()) << "nothing opens";
    EXPECT_EQ(window.session().track(), shown);
    EXPECT_TRUE(window.status().contains("notes.txt: .txt files are not opened")) << window.status();
}

TEST(Drop, FortyEightKilohertzIsRefusedAndTheShownTrackStays)
{
    Library library;
    MainWindow window(library.music, library.index);
    window.openFile(library.first);
    ASSERT_TRUE(shows(window, library.first));
    const auto shown = window.session().track();

    ASSERT_TRUE(dropOn(window.library(), pathsOf({library.audio("high.wav", 48000.0)})));
    EXPECT_FALSE(window.session().loading()) << "no load is even started";
    EXPECT_FALSE(window.status().contains("Opening")) << window.status();
    uitest::pumpFor(50);
    EXPECT_FALSE(window.session().loading());
    EXPECT_EQ(window.session().track(), shown);
    EXPECT_TRUE(window.status().contains("high.wav is 48000 Hz")) << window.status();
}

TEST(Drop, SeveralFilesOpenTheFirstThatCanAndReportTheRest)
{
    Library library;
    MainWindow window(library.music, library.index);
    const auto first = library.audio("first.flac");
    const auto second = library.audio("second.wav");
    int asked = 0;
    window.askToQueue = [&asked](const juce::String&, std::function<void(bool)> reply) {
        ++asked;
        reply(false);
    };
    juce::StringArray said;
    window.onStatus = [&said](const juce::String& text) { said.add(text); };
    ASSERT_TRUE(dropOn(window.library(), pathsOf({library.text("notes.txt"), first, second})));
    ASSERT_TRUE(shows(window, first)) << window.status();
    uitest::pumpFor(50);
    EXPECT_EQ(window.session().track()->file, first) << "the first, not the last";
    EXPECT_TRUE(window.status().contains("Original only")) << window.status();
    EXPECT_TRUE(window.status().contains("1 more file dropped")) << window.status();
    // Two separable originals go to the library's drop, which needs a separation server: none is set here,
    // so it is refused in plain words before any question.
    EXPECT_EQ(asked, 0) << said.joinIntoString("\n");
    EXPECT_TRUE(said.joinIntoString("\n").contains("Separation not started")) << said.joinIntoString("\n");
    EXPECT_TRUE(window.status().contains("notes.txt: .txt files are not opened")) << window.status();
}

TEST(Drop, TheShownTrackIsNotReloaded)
{
    Library library;
    MainWindow window(library.music, library.index);
    const auto file = library.audio("song.flac");
    ASSERT_TRUE(dropOn(window.library(), pathsOf({file})));
    ASSERT_TRUE(shows(window, file));
    const auto shown = window.session().track();

    ASSERT_TRUE(dropOn(window.library(), pathsOf({file})));
    EXPECT_FALSE(window.session().loading()) << "no reload starts";
    uitest::pumpFor(50);
    EXPECT_EQ(window.session().track(), shown);
    EXPECT_TRUE(window.status().contains("song.flac is already open")) << window.status();
}

TEST(Drop, APlayingTrackStopsForTheDroppedOne)
{
    Library library;
    MainWindow window(library.music, library.index);
    window.openFile(library.first);
    ASSERT_TRUE(shows(window, library.first));
    window.transport().pressPlayPause();
    deckplay::render(window.session(), 1);
    ASSERT_TRUE(window.session().transport().playing());

    const auto file = library.audio("song.flac");
    window.shiftKey().state().toggle(); // a playing deck takes a load only with SHIFT (Load Lock)
    ASSERT_TRUE(dropOn(window.library(), pathsOf({file})));
    ASSERT_TRUE(shows(window, file)) << window.status();
    EXPECT_FALSE(window.session().transport().playing()) << "the old track stopped, the new one waits for Play";
    EXPECT_EQ(window.session().transport().positionFrames(), 0);
}

TEST(Drop, TheDroppedFileIsNeverWritten)
{
    Library library;
    const auto files = {library.audio("a.wav"), library.audio("b.aiff"), library.audio("c.flac")};
    std::vector<std::string> hashes;
    std::vector<juce::Time> times;
    for (const auto& file : files)
    {
        hashes.push_back(sha256Of(file));
        times.push_back(file.getLastModificationTime());
    }
    {
        MainWindow window(library.music, library.index);
        for (const auto& file : files)
        {
            window.shiftKey().state().toggle(); // the one before plays (Load Lock)
            ASSERT_TRUE(dropOn(window.library(), pathsOf({file})));
            ASSERT_TRUE(shows(window, file)) << window.status();
            window.transport().pressPlayPause();
            deckplay::render(window.session(), 1);
            window.keyPressedInContent(juce::KeyPress('s', juce::ModifierKeys::commandModifier, 0));
        }
    }
    size_t i = 0;
    for (const auto& file : files)
    {
        EXPECT_EQ(sha256Of(file), hashes[i]) << file.getFileName();
        EXPECT_EQ(file.getLastModificationTime(), times[i]) << file.getFileName();
        ++i;
    }
    EXPECT_EQ(library.drops.findChildFiles(juce::File::findFilesAndDirectories, false).size(), 3)
        << "nothing copied, moved or written beside them";
    EXPECT_EQ(library.music.findChildFiles(juce::File::findFilesAndDirectories, true).size(), 1)
        << "nothing copied into the library";
}

TEST(Drop, TheHighlightShowsWhileFilesAreOverTheWindow)
{
    Library library;
    MainWindow window(library.music, library.index);
    auto* target = dropTargetAbove(window.library());
    ASSERT_NE(target, nullptr);
    const auto paths = pathsOf({library.audio("song.flac")});

    EXPECT_FALSE(window.dropHighlighted());
    target->fileDragEnter(paths, 5, 5);
    EXPECT_TRUE(window.dropHighlighted());
    target->fileDragExit(paths);
    EXPECT_FALSE(window.dropHighlighted()) << "back to normal when the drag leaves";

    target->fileDragEnter(paths, 5, 5);
    target->filesDropped(paths, 5, 5);
    EXPECT_FALSE(window.dropHighlighted()) << "and after the drop";

    target->fileDragEnter(pathsOf({library.text("notes.txt")}), 5, 5);
    target->filesDropped(pathsOf({library.text("notes.txt")}), 5, 5);
    EXPECT_FALSE(window.dropHighlighted()) << "and after a refused drop";
}

TEST(Drop, TheSettingsWindowTakesNoDrops)
{
    Library library;
    MainWindow window(library.music, library.index);
    window.openSettings();
    ASSERT_NE(window.settingsPanel(), nullptr);
    EXPECT_EQ(dropTargetAbove(*window.settingsPanel()), nullptr) << "a drop on the Settings window is ignored";

    const auto file = library.audio("song.flac");
    ASSERT_TRUE(dropOn(window.library(), pathsOf({file}))) << "the main window still takes files";
    ASSERT_TRUE(shows(window, file)) << window.status();
}

TEST(Drop, TheHighlightAndTheBarPaint)
{
    Library library;
    MainWindow window(library.music, library.index);
    auto* target = dropTargetAbove(window.library());
    ASSERT_NE(target, nullptr);
    const auto file = library.audio("song.flac");
    const auto paths = pathsOf({file});
    const auto edge = leftEdge(window);

    EXPECT_LT(pixelsLike(snapshotOf(window), edge, palette::selected), 10) << "no highlight before a drag";
    target->fileDragEnter(paths, 5, 5);
    EXPECT_GT(pixelsLike(snapshotOf(window), edge, palette::selected), edge.getHeight())
        << "the window's edge lights up while a file is over it";
    target->fileDragExit(paths);
    EXPECT_LT(pixelsLike(snapshotOf(window), edge, palette::selected), 10) << "and goes back";

    EXPECT_FALSE(window.originalOnlyBar().isVisible()) << "no bar without an original-only track";
    target->fileDragEnter(paths, 5, 5);
    target->filesDropped(paths, 5, 5);
    ASSERT_TRUE(shows(window, file)) << window.status();
    auto& bar = window.originalOnlyBar();
    ASSERT_TRUE(bar.isVisible());
    EXPECT_GT(bar.getHeight(), 0);
    EXPECT_GT(uitest::pixelsUnlike(snapshotOf(window), bar.getBoundsInParent(), palette::background), 200)
        << "the bar draws its text and its key";
}

TEST(Drop, PicturesWhenAsked)
{
    const auto folder = juce::SystemStats::getEnvironmentVariable("A3TUNES_TEST_PICTURES", {});
    if (folder.isEmpty())
        GTEST_SKIP() << "A3TUNES_TEST_PICTURES is not set";
    Library library;
    MainWindow window(library.music, library.index);
    ASSERT_TRUE(uitest::pumpUntil([&] { return !window.scanning(); }, 10000));
    const auto file = library.audio("song.flac");
    ASSERT_TRUE(dropOn(window.library(), pathsOf({file})));
    ASSERT_TRUE(shows(window, file)) << window.status();
    window.refreshTransport();

    const auto write = [&folder](const juce::Image& image, const juce::String& name) {
        const auto out = juce::File(folder).getChildFile(name);
        out.deleteFile();
        juce::FileOutputStream stream(out);
        ASSERT_TRUE(stream.openedOk());
        EXPECT_TRUE(juce::PNGImageFormat().writeImageToStream(image, stream));
    };
    write(snapshotOf(window), "original-only-bar.png");
    auto* target = dropTargetAbove(window.library());
    target->fileDragEnter(pathsOf({library.audio("next.wav")}), 5, 5);
    write(snapshotOf(window), "drop-highlight.png");
    target->fileDragExit({});
}

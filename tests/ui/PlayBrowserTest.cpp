// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "ui/DeckEngine.h"
#include "ui/DeckHeader.h"
#include "ui/DeckOverview.h"
#include "ui/DeckTempoRow.h"
#include "ui/EditorSession.h"
#include "ui/HotCuePads.h"
#include "ui/LibraryColumns.h"
#include "ui/LibraryDivider.h"
#include "ui/LibraryList.h"
#include "ui/MainWindow.h"
#include "ui/MixerPanel.h"
#include "ui/OutputLevels.h"
#include "ui/SettingsWindow.h"
#include "ui/Settings.h"
#include "ui/ShotKeys.h"
#include "ui/SphereBlobs.h"
#include "ui/TabBar.h"
#include "ui/TransportBar.h"
#include "ui/WaveformStrip.h"
#include "DeckPlay.h"
#include "MessagePump.h"
#include "TinyA3mkv.h"

#include <EventDocument.h>
#include <SphereView.h>

#include <gtest/gtest.h>

// The PLAY page with the library under the decks (mockup play-mirrored, 2026-12-09): the one library list
// laid out under the decks' frames, loading from it without a question.
namespace
{
constexpr int blockSize = 256;
const juce::Point<int> laptopSizes[] = {{1366, 768}, {1440, 900}, {1920, 1080}};

struct PlayBrowser : ::testing::Test
{
    tiny::TempDir temp;
    juce::File music = temp.dir.getChildFile("music");
    juce::File config = temp.dir.getChildFile("config");
    juce::File four, two;
    std::unique_ptr<MainWindow> window;

    PlayBrowser()
    {
        music.createDirectory();
        tiny::Spec a;
        a.title = "Four";
        a.seconds = 6.0;
        four = tiny::write(music, "four", a);
        tiny::Spec b;
        b.title = "Two";
        b.stems = 2;
        b.seconds = 6.0;
        two = tiny::write(music, "two", b);
        open();
    }

    ~PlayBrowser() override { close(); }

    // `rows`: the tracks the music folder holds by then.
    void open(int rows = 2)
    {
        window = std::make_unique<MainWindow>(music, temp.dir.getChildFile("library.json"), SettingsPlace{config, {}, {}, {}});
        deckplay::prepare(session(), blockSize);
        window->askAboutUnsaved = [](std::function<void(MainWindow::UnsavedChoice)>) {
            ADD_FAILURE() << "a load from the browser asks nothing";
        };
        EXPECT_TRUE(uitest::pumpUntil([&] { return !window->scanning() && window->library().rowCount() == rows; }, 10000));
        window->library().sortBy(LibraryList::title, true); // Four, Two
    }

    void close()
    {
        if (window == nullptr)
            return;
        for (int d = 0; d < DeckEngine::decks; ++d)
            session().decks().deck(d).player().pause();
        window.reset();
    }

    EditorSession& session() { return window->session(); }
    StemDeckPlayer& player(int deck) { return session().decks().deck(deck).player(); }
    LibraryList& library() { return window->library(); }

    int rowOf(const juce::String& title)
    {
        for (int row = 0; row < library().rowCount(); ++row)
            if (library().textAt(row, LibraryList::title) == title)
                return row;
        return -1;
    }

    bool loaded(int deck, const juce::File& file)
    {
        return uitest::pumpUntil([&] {
            const auto track = session().trackOf(deck);
            return track != nullptr && track->file == file && !session().loading() && player(deck).isReady();
        });
    }

    void blocks(int count)
    {
        juce::AudioBuffer<float> buffer(2, blockSize);
        for (int b = 0; b < count; ++b)
            session().decks().getNextAudioBlock(juce::AudioSourceChannelInfo(buffer));
    }

    void showPlay() { window->tabBar().select(tabs::Tab::play); }

    juce::Rectangle<int> page() { return window->getContentComponent()->getLocalBounds(); }
};

std::vector<juce::Component*> visibleOf(const std::vector<juce::Component*>& components)
{
    std::vector<juce::Component*> out;
    for (auto* c : components)
        if (c->isVisible())
            out.push_back(c);
    return out;
}
} // namespace

// The divider between the decks and the library (mockup play-mirrored): dragged, the library grows or
// shrinks by as much; a double click puts it back; EDIT has none. (Kept for the session: Settings is
// another branch's, so the share is not saved yet.)
TEST_F(PlayBrowser, TheDividerSetsTheLibrarysHeight)
{
    showPlay();
    window->setSize(1920, 1080);
    auto& divider = window->libraryDivider();
    ASSERT_TRUE(divider.isVisible());
    EXPECT_GE(divider.getY(), window->shotKeys(0).getBottom()) << "under the decks";
    EXPECT_LE(divider.getBottom(), library().getY()) << "over the library";
    EXPECT_GT(divider.getWidth(), page().getWidth() * 9 / 10);
    const auto libraryTop = library().getY();
    const auto dividerTop = divider.getY();
    ASSERT_TRUE(divider.onDrag != nullptr);
    divider.onDrag(dividerTop - 100);
    EXPECT_NEAR(divider.getY(), dividerTop - 100, 1);
    EXPECT_NEAR(library().getY(), libraryTop - 100, 1) << "the library 100 taller";
    window->setSize(1920, 1080);
    EXPECT_NEAR(library().getY(), libraryTop - 100, 1) << "kept through a relayout";
    divider.onReset();
    EXPECT_EQ(library().getY(), libraryTop);
    divider.onDrag(0);
    EXPECT_GE(divider.getY(), window->shotKeys(0).getBottom()) << "the decks keep their rows";
    window->tabBar().select(tabs::Tab::edit);
    EXPECT_FALSE(divider.isVisible());
}

// The library is always the lower part of PLAY: under both decks' frames, across the page, beside nothing.
TEST_F(PlayBrowser, TheLibraryLiesUnderTheDecksOnThePlayPage)
{
    showPlay();
    for (const auto size : laptopSizes)
    {
        window->setSize(size.x, size.y);
        const auto where = juce::String(size.x) + "x" + juce::String(size.y);
        ASSERT_TRUE(library().isVisible()) << where;
        EXPECT_TRUE(library().isPlayBrowser());
        std::vector<juce::Component*> parts{&window->deckHeader(0), &window->deckHeader(1), &window->hotCuePads(0),
                                            &window->hotCuePads(1), &window->dualStrip(0), &window->dualStrip(1),
                                            &window->deckOverview(0), &window->deckOverview(1), &window->deckSphere(0),
                                            &window->deckSphere(1), &window->tempoRow(0), &window->tempoRow(1),
                                            &window->shotKeys(0), &window->shotKeys(1), &library()};
        for (auto* c : parts)
        {
            EXPECT_TRUE(c->isVisible()) << where;
            EXPECT_FALSE(c->getBounds().isEmpty()) << where;
            EXPECT_TRUE(page().contains(c->getBounds())) << where;
            for (auto* other : parts)
                if (other != c)
                    EXPECT_FALSE(c->getBounds().intersects(other->getBounds())) << where;
        }
        EXPECT_FALSE(window->transport().isVisible()) << "PLAY's keys are the decks' own, " << where;
        for (int d = 0; d < DeckEngine::decks; ++d)
            EXPECT_LT(window->hotCuePads(d).getBottom(), library().getY()) << where;
        EXPECT_LT(window->mixerPanel().getBottom(), library().getY());
        EXPECT_GE(library().getWidth(), page().getWidth() * 95 / 100) << where;
        EXPECT_GE(library().getHeight(), page().getHeight() / 5) << where;
    }
}

// On PLAY each channel stands in its deck's tiles (mockup play-mirrored): VOLUME innermost, the outer column
// with the S|O switch over FILTER; on EDIT the columns again, without S|O.
TEST_F(PlayBrowser, TheMixerStandsInEachDecksTiles)
{
    showPlay();
    window->setSize(1920, 1080);
    auto& mixer = window->mixerPanel();
    for (int d = 0; d < DeckEngine::decks; ++d)
    {
        const auto volume = mixer.slider(MixerPanel::Control::volume, d).getBounds();
        const auto modes = mixer.modeSwitch(d).getBounds();
        const auto filter = mixer.slider(MixerPanel::Control::filter, d).getBounds();
        EXPECT_TRUE(mixer.modeSwitch(d).isVisible()) << d;
        EXPECT_LT(modes.getBottom(), filter.getY()) << d;
        if (d == 0)
            EXPECT_LT(modes.getRight(), volume.getX()) << "A: the outer column at the left";
        else
            EXPECT_GT(modes.getX(), volume.getRight()) << "B: the outer column at the right";
    }
    window->tabBar().select(tabs::Tab::edit);
    for (int d = 0; d < DeckEngine::decks; ++d)
    {
        EXPECT_FALSE(mixer.modeSwitch(d).isVisible()) << d;
    }
}

TEST_F(PlayBrowser, SelectionSearchAndSortStayAcrossThePages)
{
    window->setSize(1440, 900);
    window->tabBar().select(tabs::Tab::edit);
    library().sortBy(LibraryList::title, false); // Two, Four
    library().setSearchText("o");
    library().selectRow(1);
    ASSERT_EQ(library().textAt(1, LibraryList::title), "Four");
    showPlay();
    EXPECT_EQ(library().textAt(0, LibraryList::title), "Two");
    EXPECT_EQ(library().selectedRow(), 1);
    window->tabBar().select(tabs::Tab::edit);
    EXPECT_EQ(library().selectedRow(), 1);
    EXPECT_EQ(library().textAt(1, LibraryList::title), "Four");
}

// The phones' MIX is saved when chosen and set again at start (the Mixer and the pot).
TEST_F(PlayBrowser, ThePhonesMixIsSavedAndComesBackAtStart)
{
    window->outputLevels().mixPot().setValue(0.3, juce::sendNotificationSync);
    const auto saved = loadSettings(settingsFileIn(config));
    EXPECT_FLOAT_EQ(saved.settings.phonesMix, 0.3f) << saved.problem;
    close();
    open();
    EXPECT_FLOAT_EQ(session().decks().mixer().phonesMix.load(), 0.3f);
    EXPECT_FLOAT_EQ((float)window->outputLevels().mixPot().getValue(), 0.3f);
}

// Enter (and a double click, the same openRow) loads the highlighted row into the selected deck, also
// while that deck plays: no question; the other deck plays on.
TEST_F(PlayBrowser, EnterLoadsIntoTheSelectedDeckWithoutAQuestion)
{
    window->openFileInto(0, four);
    ASSERT_TRUE(loaded(0, four));
    window->openFileInto(1, four);
    ASSERT_TRUE(loaded(1, four));
    showPlay();
    player(0).play();
    player(1).play();
    blocks(4);
    const auto seeksA = player(0).seeks();
    window->selectDeck(1);
    library().selectRow(rowOf("Two"));
    library().openSelected();
    ASSERT_TRUE(loaded(1, two)) << window->status();
    EXPECT_EQ(session().transport().selected(), 1) << "the loaded deck stays selected";
    EXPECT_TRUE(player(0).isPlaying()) << "A plays on";
    EXPECT_EQ(player(0).seeks(), seeksA);
}

TEST_F(PlayBrowser, ARowDroppedOnADeckLoadsThatDeck)
{
    window->setSize(1440, 900);
    showPlay();
    auto* target = dynamic_cast<juce::DragAndDropTarget*>(window->getContentComponent());
    ASSERT_NE(target, nullptr) << "the page takes drops of rows";
    juce::SparseSet<int> rows;
    rows.addRange({rowOf("Two"), rowOf("Two") + 1});
    const auto description = library().dragDescription(rows);
    const juce::DragAndDropTarget::SourceDetails onB(description, &library(), window->deckOverview(1).getBounds().getCentre());
    EXPECT_TRUE(target->isInterestedInDragSource(onB));
    EXPECT_FALSE(target->isInterestedInDragSource({juce::var("text"), &library(), onB.localPosition}));
    target->itemDropped(onB);
    ASSERT_TRUE(loaded(1, two));
    EXPECT_EQ(session().trackOf(0), nullptr) << "A untouched";
    EXPECT_EQ(session().transport().selected(), 1);

    showPlay();
    rows.clear();
    rows.addRange({rowOf("Four"), rowOf("Four") + 1});
    target->itemDropped({library().dragDescription(rows), &library(), window->deckSphere(0).getBounds().getCentre()});
    ASSERT_TRUE(loaded(0, four));
    EXPECT_EQ(session().transport().selected(), 0);

    showPlay();
    target->itemDropped({library().dragDescription(rows), &library(), library().getBounds().getCentre()});
    uitest::pumpFor(50);
    EXPECT_EQ(session().trackOf(1)->file, two) << "a drop on the list itself loads nothing";
}

TEST_F(PlayBrowser, TheRowsOfTheLoadedTracksCarryTheirDecksBadge)
{
    window->openFileInto(0, four);
    ASSERT_TRUE(loaded(0, four));
    window->openFileInto(1, two);
    ASSERT_TRUE(loaded(1, two));
    window->refreshTransport();
    EXPECT_EQ(library().badgeAt(rowOf("Four")), "A");
    EXPECT_EQ(library().badgeAt(rowOf("Two")), "B");
    window->openFileInto(1, four);
    ASSERT_TRUE(loaded(1, four));
    window->refreshTransport();
    EXPECT_EQ(library().badgeAt(rowOf("Four")), "AB");
    EXPECT_EQ(library().badgeAt(rowOf("Two")), "");
}

TEST_F(PlayBrowser, PlaybackGoesOnWhileThePagesSwitch)
{
    window->openFileInto(0, four);
    ASSERT_TRUE(loaded(0, four));
    window->tabBar().select(tabs::Tab::play);
    player(0).play();
    blocks(4);
    const auto seeks = player(0).seeks();
    for (const auto tab : {tabs::Tab::edit, tabs::Tab::play, tabs::Tab::edit, tabs::Tab::play})
    {
        window->tabBar().select(tab);
        window->refreshTransport();
        blocks(2);
        EXPECT_TRUE(player(0).isPlaying());
    }
    window->tabBar().select(tabs::Tab::edit);
    EXPECT_TRUE(player(0).isPlaying());
    EXPECT_EQ(player(0).seeks(), seeks) << "never moved";
}

// Not a check: pictures of PLAY and EDIT at 1366x768 and 1920x1080 when A3TUNES_TEST_PICTURES
// names a folder. A3TUNES_TEST_LIBRARY is a folder of copies of real sets (its first two by title on the
// decks unless A3TUNES_TEST_SET_A / _B name others); without it the fixtures'.
TEST_F(PlayBrowser, PicturesWhenAsked)
{
    const auto folder = juce::SystemStats::getEnvironmentVariable("A3TUNES_TEST_PICTURES", {});
    if (folder.isEmpty())
        GTEST_SKIP() << "A3TUNES_TEST_PICTURES is not set";
    const auto libraryDir = juce::SystemStats::getEnvironmentVariable("A3TUNES_TEST_LIBRARY", music.getFullPathName());
    close();
    // Settings of their own: the fixture's window added its music folder to `config`'s.
    window = std::make_unique<MainWindow>(juce::File(libraryDir), temp.dir.getChildFile("pictures-library.json"),
                                          SettingsPlace{temp.dir.getChildFile("pictures-config"), {}, {}, {}});
    deckplay::prepare(session(), blockSize);
    ASSERT_TRUE(uitest::pumpUntil([&] { return !window->scanning() && library().rowCount() >= 2; }, 120000));
    library().sortBy(LibraryList::artist, true);
    const auto setA = juce::File(juce::SystemStats::getEnvironmentVariable("A3TUNES_TEST_SET_A", four.getFullPathName()));
    const auto setB = juce::File(juce::SystemStats::getEnvironmentVariable("A3TUNES_TEST_SET_B", two.getFullPathName()));
    window->setSize(1920, 1080);
    window->openFileInto(0, setA);
    ASSERT_TRUE(uitest::pumpUntil([&] { return session().trackOf(0) != nullptr && !session().loading() && player(0).isReady(); }, 120000));
    window->openFileInto(1, setB);
    ASSERT_TRUE(uitest::pumpUntil([&] { return session().trackOf(1) != nullptr && !session().loading() && player(1).isReady(); }, 120000));
    for (int pad = 0; pad < 3; ++pad)
    {
        player(0).setPosition(56.0 + 4.0 * pad);
        window->hotCuePads(0).pressPad(pad);
    }
    player(1).setPosition(70.0);
    window->hotCuePads(1).pressPad(0);
    for (int d = 0; d < DeckEngine::decks; ++d)
        player(d).pause();
    player(0).setPosition(62.9);
    player(1).setPosition(77.9);
    player(0).play();
    player(1).play();
    window->selectDeck(0);
    library().selectRow(std::min(3, library().rowCount() - 1));

    const auto picture = [&](const juce::String& name) {
        auto* content = window->getContentComponent();
        const auto image = content->createComponentSnapshot(content->getLocalBounds());
        const auto out = juce::File(folder).getChildFile(name);
        out.deleteFile();
        juce::FileOutputStream stream(out);
        ASSERT_TRUE(stream.openedOk());
        EXPECT_TRUE(juce::PNGImageFormat().writeImageToStream(image, stream));
    };
    window->tabBar().select(tabs::Tab::play);
    for (const auto size : {juce::Point<int>{1366, 768}, juce::Point<int>{1920, 1080}})
    {
        window->setSize(size.x, size.y);
        for (int tick = 0; tick < 5; ++tick)
        {
            blocks(44100 / blockSize / 10);
            uitest::pumpFor(35);
        }
        window->refreshTransport();
        picture("play-" + juce::String(size.x) + "x" + juce::String(size.y) + ".png");
    }
    window->tabBar().select(tabs::Tab::edit);
    for (const auto size : {juce::Point<int>{1366, 768}, juce::Point<int>{1920, 1080}})
    {
        window->setSize(size.x, size.y);
        for (int tick = 0; tick < 5; ++tick)
        {
            blocks(44100 / blockSize / 10);
            uitest::pumpFor(35);
        }
        window->refreshTransport();
        picture("edit-" + juce::String(size.x) + "x" + juce::String(size.y) + ".png");
    }
    for (int d = 0; d < DeckEngine::decks; ++d)
        player(d).pause();

    // The settings, a picture per category: the window at its opening width, as tall as the content or
    // the screen, whichever is less.
    window->openSettings();
    auto& panel = *window->settingsPanel();
    auto* scroller = panel.findParentComponentOfClass<juce::Viewport>();
    ASSERT_NE(scroller, nullptr);
    const auto openingWidth = scroller->getWidth();
    const std::pair<SettingsPanel::Category, const char*> categories[] = {{SettingsPanel::Category::library, "library"},
                                                                          {SettingsPanel::Category::output, "output"},
                                                                          {SettingsPanel::Category::separation, "separation"}};
    for (const auto size : {juce::Point<int>{1366, 768}, juce::Point<int>{1920, 1080}})
        for (const auto& [category, word] : categories)
        {
            panel.showCategory(category);
            scroller->setSize(openingWidth, std::min(size.y - size.y / 10, panel.naturalHeight()));
            const auto image = scroller->createComponentSnapshot(scroller->getLocalBounds());
            const auto out = juce::File(folder).getChildFile(juce::String("settings-") + word + "-" + juce::String(size.x) + "x"
                                                             + juce::String(size.y) + ".png");
            out.deleteFile();
            juce::FileOutputStream stream(out);
            ASSERT_TRUE(stream.openedOk());
            EXPECT_TRUE(juce::PNGImageFormat().writeImageToStream(image, stream));
        }
}

// The LOAD key of a deck's PLAY tile loads the highlighted row into that deck (the library has no keys of its own; it does the
// same), whichever deck is selected.
TEST_F(PlayBrowser, ThePlayTilesLoadKeyLoadsTheHighlightedRowIntoItsDeck)
{
    showPlay();
    window->selectDeck(0);
    library().selectRow(rowOf("Two"));
    window->tempoRow(1).loadKey().triggerClick();
    uitest::pumpFor(20);
    ASSERT_TRUE(loaded(1, two)) << window->status();
    EXPECT_EQ(session().trackOf(0), nullptr) << "deck A stays empty";
}

// ---- 2026-12-20: the library refreshes by itself and by REFRESH; renames, columns and open folders are kept -------

namespace
{
// A directory's time has the file system's resolution: a step past it, so a change in it shows.
void pastAFolderTick()
{
    juce::Thread::sleep(20);
}
} // namespace

TEST_F(PlayBrowser, RefreshFindsANewFileAndForgetsADeletedOne)
{
    tiny::Spec spec;
    spec.title = "Three";
    spec.seconds = 1.0;
    const auto three = tiny::write(music.getChildFile("new"), "three", spec);
    showPlay();
    EXPECT_TRUE(library().refreshKey().isVisible()) << "REFRESH is seen where the library is used";
    library().refreshKey().triggerClick();
    ASSERT_TRUE(uitest::pumpUntil([&] { return !window->scanning() && library().rowCount() == 3; }, 10000))
        << window->status();
    ASSERT_TRUE(three.deleteFile());
    library().refreshKey().triggerClick();
    EXPECT_TRUE(uitest::pumpUntil([&] { return !window->scanning() && library().rowCount() == 2; }, 10000))
        << window->status();
    EXPECT_EQ(rowOf("Three"), -1);
}

// The quiet look: the window to the front, or the PLAY page again, finds a file copied into a folder meanwhile.
TEST_F(PlayBrowser, TheLibrarysLookFindsAFileCopiedInMeanwhile)
{
    pastAFolderTick();
    tiny::Spec spec;
    spec.title = "Three";
    spec.seconds = 1.0;
    tiny::write(music, "three", spec);
    window->checkLibrary();
    ASSERT_TRUE(uitest::pumpUntil([&] { return !window->scanning() && library().rowCount() == 3; }, 10000))
        << window->status();

    window->tabBar().select(tabs::Tab::edit);
    pastAFolderTick();
    spec.title = "Four again";
    tiny::write(music.getChildFile("sub"), "five", spec);
    showPlay();
    EXPECT_TRUE(uitest::pumpUntil([&] { return !window->scanning() && library().rowCount() == 4; }, 10000))
        << "the PLAY page's library looks again: " << window->status();

    const auto status = window->status();
    window->checkLibrary();
    uitest::pumpUntil([&] { return !window->scanning(); }, 5000);
    EXPECT_EQ(window->status(), status) << "nothing changed: the look says nothing";
}

// NEW PLAYLIST, then its name typed: the playlist's file is renamed, its old name gone.
TEST_F(PlayBrowser, ANewPlaylistIsNamedAndItsFileRenamed)
{
    showPlay();
    window->setSize(1920, 1080);
    library().newPlaylistKey().triggerClick();
    uitest::pumpFor(20);
    ASSERT_TRUE(library().isRenaming());
    const auto playlists = LibraryIndex::playlistFolder(temp.dir.getChildFile("library.json"));
    EXPECT_TRUE(playlists.getChildFile("Playlist 1.m3u8").existsAsFile());
    library().renameField().setText("Opening");
    library().confirmRename();
    EXPECT_FALSE(library().isRenaming()) << window->status();
    EXPECT_TRUE(playlists.getChildFile("Opening.m3u8").existsAsFile());
    EXPECT_FALSE(playlists.getChildFile("Playlist 1.m3u8").exists());
    EXPECT_TRUE(library().sourcesShown().contains("Opening"));

    close();
    open();
    EXPECT_TRUE(library().sourcesShown().contains("Opening")) << "after a restart too";
    EXPECT_FALSE(library().sourcesShown().contains("Playlist 1"));
}

TEST_F(PlayBrowser, TheColumnsAndTheOpenFoldersAreSavedAndComeBack)
{
    tiny::Spec spec;
    spec.title = "Deep";
    spec.seconds = 1.0;
    tiny::write(music.getChildFile("sub"), "deep", spec);
    library().refreshKey().triggerClick();
    ASSERT_TRUE(uitest::pumpUntil([&] { return !window->scanning() && library().rowCount() == 3; }, 10000));
    library().chooseColumn(librarycolumns::bpm);
    const auto key = "folder:" + music.getFullPathName();
    ASSERT_NE(library().treeItem(key), nullptr);
    library().treeItem(key)->setOpen(true);
    const auto saved = loadSettings(settingsFileIn(config)).settings;
    EXPECT_TRUE(saved.libraryColumns.contains("bpm"));
    EXPECT_TRUE(saved.libraryOpen.contains(key));

    close();
    open(3);
    EXPECT_TRUE(library().shownColumns().contains(librarycolumns::bpm));
    ASSERT_NE(library().treeItem(key), nullptr);
    EXPECT_TRUE(library().treeItem(key)->isOpen());
    EXPECT_NE(library().treeItem("folder:" + music.getChildFile("sub").getFullPathName()), nullptr);
}

// Not a check: the PLAY page with the library made tall (the divider up), its tree with sub-folders and the TAGS
// branch open, more columns and REFRESH, at 1920x1080 and 1366x768, when A3TUNES_TEST_PICTURES names a folder.
TEST_F(PlayBrowser, LibraryBrowsePicturesWhenAsked)
{
    const auto folder = juce::SystemStats::getEnvironmentVariable("A3TUNES_TEST_PICTURES", {});
    if (folder.isEmpty())
        GTEST_SKIP() << "A3TUNES_TEST_PICTURES is not set";
    tiny::Spec spec;
    spec.seconds = 1.0;
    spec.genre = "Deep House";
    for (const auto* name : {"house/Glow", "house/deep/Lanterns", "techno/Night", "techno/peak/Tidal"})
    {
        const auto path = juce::String(name);
        spec.title = path.fromLastOccurrenceOf("/", false, false);
        spec.myTags = juce::StringArray{spec.title.length() % 2 == 0 ? "Peak" : "Warm", "rolling"};
        tiny::write(music.getChildFile(path.upToLastOccurrenceOf("/", false, false)), spec.title.toLowerCase(), spec);
    }
    library().refreshKey().triggerClick();
    ASSERT_TRUE(uitest::pumpUntil([&] { return !window->scanning() && library().rowCount() == 6; }, 20000));
    showPlay();
    library().setOpenNodes({"folder:" + music.getFullPathName(), "folder:" + music.getChildFile("house").getFullPathName(),
                            "folder:" + music.getChildFile("techno").getFullPathName(), "tags:My tags"});
    library().setShownColumns({librarycolumns::title, librarycolumns::artist, librarycolumns::bpm, librarycolumns::genre,
                               librarycolumns::myTags, librarycolumns::length, librarycolumns::status});
    library().clickTreeItem("folder:" + music.getChildFile("house").getFullPathName());
    for (const auto size : {juce::Point<int>{1920, 1080}, juce::Point<int>{1366, 768}})
    {
        window->setSize(size.x, size.y);
        window->libraryDivider().onDrag(size.y / 4);
        uitest::pumpFor(50);
        auto* content = window->getContentComponent();
        const auto image = content->createComponentSnapshot(content->getLocalBounds());
        const auto out = juce::File(folder).getChildFile("page-library-browse-" + juce::String(size.x) + "x" + juce::String(size.y) + ".png");
        out.deleteFile();
        juce::FileOutputStream stream(out);
        ASSERT_TRUE(stream.openedOk());
        EXPECT_TRUE(juce::PNGImageFormat().writeImageToStream(image, stream));
    }
}

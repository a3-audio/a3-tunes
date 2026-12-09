// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "ui/DeckEngine.h"
#include "ui/DeckHeader.h"
#include "ui/DeckOverview.h"
#include "ui/EditorSession.h"
#include "ui/HotCuePads.h"
#include "ui/LibraryList.h"
#include "ui/MainWindow.h"
#include "ui/MixerPanel.h"
#include "ui/OutputLevels.h"
#include "ui/SettingsWindow.h"
#include "ui/PlayLayoutSwitch.h"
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

// The PLAY page with the library under the decks (DECKS | SPLIT | BROWSE, mockup
// tunes-rekordbox-2026-12-08): the one library list laid out under the decks, loading from it without
// a question, and the layout kept in settings.json.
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

    void open()
    {
        window = std::make_unique<MainWindow>(music, temp.dir.getChildFile("library.json"), SettingsPlace{config, {}, {}, {}});
        deckplay::prepare(session(), blockSize);
        window->askAboutUnsaved = [](std::function<void(MainWindow::UnsavedChoice)>) {
            ADD_FAILURE() << "a load from the browser asks nothing";
        };
        EXPECT_TRUE(uitest::pumpUntil([&] { return !window->scanning() && window->library().rowCount() == 2; }, 10000));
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

    void showPlay(PlayLayout layout)
    {
        window->tabBar().select(tabs::Tab::play);
        window->playLayoutSwitch().select(layout);
    }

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

TEST(PlayLayoutSwitch, APressLightsItsKeyAndTellsTheWindowOnce)
{
    PlayLayoutSwitch layouts;
    std::vector<PlayLayout> told;
    layouts.onChange = [&told](PlayLayout layout) { told.push_back(layout); };
    EXPECT_EQ(layouts.layout(), PlayLayout::decks);
    EXPECT_TRUE(layouts.key(PlayLayout::decks).getToggleState());
    layouts.select(PlayLayout::split);
    layouts.select(PlayLayout::split);
    EXPECT_EQ(told, std::vector<PlayLayout>{PlayLayout::split});
    EXPECT_TRUE(layouts.key(PlayLayout::split).getToggleState());
    EXPECT_FALSE(layouts.key(PlayLayout::decks).getToggleState());
    layouts.show(PlayLayout::browse);
    EXPECT_EQ(told.size(), 1u) << "showing the saved layout tells nobody";
    EXPECT_EQ(layouts.key(PlayLayout::browse).getButtonText(), "BROWSE");
}

TEST_F(PlayBrowser, TheSwitchStandsInTheTabRowOnThePlayPageOnly)
{
    for (const auto size : laptopSizes)
    {
        window->setSize(size.x, size.y);
        const auto where = juce::String(size.x) + "x" + juce::String(size.y);
        window->tabBar().select(tabs::Tab::play);
        const auto& layouts = window->playLayoutSwitch();
        ASSERT_TRUE(layouts.isVisible()) << where;
        const auto row = window->tabBar().getBounds(), box = layouts.getBounds(), levels = window->outputLevels().getBounds();
        EXPECT_EQ(box.getY(), row.getY()) << where;
        EXPECT_EQ(box.getHeight(), row.getHeight()) << "in the tab row, " << where;
        EXPECT_LE(row.getRight(), box.getX()) << "right of the tabs, " << where;
        EXPECT_LE(box.getRight(), levels.getX()) << "left of MAIN, BOOTH and PHONES, " << where;
        EXPECT_GE(box.getWidth(), PlayLayoutSwitch::widthFor(row.getHeight()) - 1) << where;
        // Every key in the row keeps its word: the switch's, and the tabs left of it (GRID read "G..." with
        // wider switch keys at 1366x768).
        const auto fits = [&](const juce::TextButton& key) {
            if (!key.isVisible())
                return;
            auto& button = const_cast<juce::TextButton&>(key);
            const auto font = key.getLookAndFeel().getTextButtonFont(button, key.getHeight());
            // LookAndFeel_V2::drawButtonText's indents either side of the text.
            const auto fontHeight = juce::roundToInt(font.getHeight() * 0.6f);
            const auto corner = std::min(key.getWidth(), key.getHeight()) / 2;
            const auto indent = std::min(fontHeight, 2 + corner / 2);
            EXPECT_GE(key.getWidth() - 2 * indent, juce::GlyphArrangement::getStringWidthInt(font, key.getButtonText()))
                << key.getButtonText() << " " << where;
        };
        for (const auto layout : playlayout::all)
            fits(layouts.key(layout));
        for (int i = 0; i < tabs::tabCount; ++i)
            fits(window->tabBar().key(tabs::tabAt(i)));
        for (int i = 0; i < tabs::subCount; ++i)
            fits(window->tabBar().key(tabs::subAt(i)));
        for (const auto tab : {tabs::Tab::browse, tabs::Tab::edit, tabs::Tab::source})
        {
            window->tabBar().select(tab);
            EXPECT_FALSE(window->playLayoutSwitch().isVisible()) << "PLAY only, " << where;
        }
    }
}

TEST_F(PlayBrowser, DecksIsThePageAsItWas)
{
    window->setSize(1440, 900);
    window->tabBar().select(tabs::Tab::play);
    EXPECT_EQ(window->playLayoutSwitch().layout(), PlayLayout::decks) << "the default";
    EXPECT_FALSE(library().isVisible());
    EXPECT_TRUE(window->shotKeys().isVisible());
    for (auto* c : std::initializer_list<juce::Component*>{&window->dualStrip(0), &window->deckSphere(0), &window->mixerPanel()})
        EXPECT_TRUE(c->isVisible());
}

TEST_F(PlayBrowser, SplitShowsTheLibraryUnderTheDecksWithTheSphereAndTheDesk)
{
    showPlay(PlayLayout::split);
    for (const auto size : laptopSizes)
    {
        window->setSize(size.x, size.y);
        const auto where = juce::String(size.x) + "x" + juce::String(size.y);
        ASSERT_TRUE(library().isVisible()) << where;
        EXPECT_TRUE(library().isPlayBrowser());
        std::vector<juce::Component*> parts{&window->deckHeader(0), &window->deckHeader(1), &window->hotCuePads(0),
                                            &window->hotCuePads(1), &window->dualStrip(0), &window->dualStrip(1),
                                            &window->deckOverview(0), &window->deckOverview(1), &window->deckSphere(0),
                                            &window->deckSphere(1), &window->mixerPanel(), &library(), &window->transport()};
        for (auto* c : parts)
        {
            EXPECT_TRUE(c->isVisible()) << where;
            EXPECT_FALSE(c->getBounds().isEmpty()) << where;
            EXPECT_TRUE(page().contains(c->getBounds())) << where;
            for (auto* other : parts)
                if (other != c)
                    EXPECT_FALSE(c->getBounds().intersects(other->getBounds())) << where;
        }
        EXPECT_FALSE(window->shotKeys().isVisible()) << "the shot keys' row makes room, as the mockup draws it";
        for (int d = 0; d < DeckEngine::decks; ++d)
            EXPECT_LE(window->deckOverview(d).getBottom(), library().getY()) << where;
        EXPECT_LE(window->mixerPanel().getBottom(), library().getY());
        EXPECT_GE(library().getHeight(), page().getHeight() * 4 / 10) << where;
        EXPECT_LT(window->dualStrip(0).getHeight(), page().getHeight() / 3) << "the lanes shrink, " << where;
    }
}

TEST_F(PlayBrowser, BrowseKeepsEachDecksHeaderPadsAndOverview)
{
    showPlay(PlayLayout::split);
    window->setSize(1920, 1080);
    const auto splitRow = library().rowBounds(0).getHeight();
    window->playLayoutSwitch().select(PlayLayout::browse);
    for (const auto size : laptopSizes)
    {
        window->setSize(size.x, size.y);
        const auto where = juce::String(size.x) + "x" + juce::String(size.y);
        for (auto* hidden : std::initializer_list<juce::Component*>{&window->dualStrip(0), &window->dualStrip(1), &window->deckSphere(0),
                                                                    &window->deckSphere(1), &window->sphereBlobs(0), &window->sphereBlobs(1),
                                                                    &window->mixerPanel(), &window->shotKeys(0), &window->shotKeys(1)})
            EXPECT_FALSE(hidden->isVisible()) << where;
        const auto shown = visibleOf({&window->deckHeader(0), &window->deckHeader(1), &window->hotCuePads(0), &window->hotCuePads(1),
                                      &window->deckOverview(0), &window->deckOverview(1), &library(), &window->transport()});
        EXPECT_EQ(shown.size(), 8u) << where;
        for (auto* c : shown)
        {
            EXPECT_TRUE(page().contains(c->getBounds())) << where;
            for (auto* other : shown)
                if (other != c)
                    EXPECT_FALSE(c->getBounds().intersects(other->getBounds())) << where;
        }
        EXPECT_GE(library().getHeight(), page().getHeight() * 6 / 10) << where;
        EXPECT_LE(window->deckOverview(0).getBottom(), library().getY());
    }
    window->setSize(1920, 1080);
    EXPECT_GE(library().rowBounds(0).getHeight(), splitRow * 3 / 2) << "taller rows for the finger";
    window->tabBar().select(tabs::Tab::browse);
    EXPECT_FALSE(library().isPlayBrowser()) << "the library page is as it was";
    EXPECT_EQ(library().rowBounds(0).getHeight(), splitRow);
}

TEST_F(PlayBrowser, SelectionSearchAndSortStayAcrossThePages)
{
    window->setSize(1440, 900);
    window->tabBar().select(tabs::Tab::browse);
    library().sortBy(LibraryList::title, false); // Two, Four
    library().setSearchText("o");
    library().selectRow(1);
    ASSERT_EQ(library().textAt(1, LibraryList::title), "Four");
    showPlay(PlayLayout::split);
    EXPECT_EQ(library().textAt(0, LibraryList::title), "Two");
    EXPECT_EQ(library().selectedRow(), 1);
    window->playLayoutSwitch().select(PlayLayout::browse);
    EXPECT_EQ(library().selectedRow(), 1);
    window->tabBar().select(tabs::Tab::browse);
    EXPECT_EQ(library().selectedRow(), 1);
    EXPECT_EQ(library().textAt(1, LibraryList::title), "Four");
}

TEST_F(PlayBrowser, TheLayoutIsSavedAndComesBackAtStart)
{
    showPlay(PlayLayout::browse);
    const auto saved = loadSettings(settingsFileIn(config));
    EXPECT_EQ(saved.settings.playLayout, PlayLayout::browse) << saved.problem;
    close();
    open();
    window->setSize(1440, 900);
    EXPECT_EQ(window->playLayoutSwitch().layout(), PlayLayout::browse);
    window->tabBar().select(tabs::Tab::play);
    EXPECT_TRUE(library().isVisible()) << "PLAY opens as it was left";
    EXPECT_FALSE(window->sphere().isVisible());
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
    showPlay(PlayLayout::split);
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

TEST_F(PlayBrowser, ARowsKeyLoadsThatDeckAndSelectsIt)
{
    window->openFileInto(0, four);
    ASSERT_TRUE(loaded(0, four));
    showPlay(PlayLayout::split);
    player(0).play();
    blocks(4);
    const auto seeksA = player(0).seeks();
    ASSERT_FALSE(library().rowLoadArea(rowOf("Two"), 1).isEmpty());
    library().pressRowLoad(rowOf("Two"), 1);
    ASSERT_TRUE(loaded(1, two));
    EXPECT_EQ(session().transport().selected(), 1);
    EXPECT_TRUE(player(0).isPlaying());
    EXPECT_EQ(player(0).seeks(), seeksA);
}

TEST_F(PlayBrowser, ARowDroppedOnADeckLoadsThatDeck)
{
    window->setSize(1440, 900);
    showPlay(PlayLayout::browse);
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

    showPlay(PlayLayout::decks);
    rows.clear();
    rows.addRange({rowOf("Four"), rowOf("Four") + 1});
    target->itemDropped({library().dragDescription(rows), &library(), window->deckHeader(0).getBounds().getCentre()});
    ASSERT_TRUE(loaded(0, four));
    EXPECT_EQ(session().transport().selected(), 0);

    showPlay(PlayLayout::split);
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

TEST_F(PlayBrowser, PlaybackGoesOnWhileTheLayoutSwitches)
{
    window->openFileInto(0, four);
    ASSERT_TRUE(loaded(0, four));
    window->tabBar().select(tabs::Tab::play);
    player(0).play();
    blocks(4);
    const auto seeks = player(0).seeks();
    for (const auto layout : {PlayLayout::split, PlayLayout::browse, PlayLayout::decks, PlayLayout::browse})
    {
        window->playLayoutSwitch().select(layout);
        window->refreshTransport();
        blocks(2);
        EXPECT_TRUE(player(0).isPlaying()) << playlayout::word(layout);
    }
    window->tabBar().select(tabs::Tab::browse);
    EXPECT_TRUE(player(0).isPlaying());
    EXPECT_EQ(player(0).seeks(), seeks) << "never moved";
}

// Not a check: pictures of DECKS, SPLIT and BROWSE at 1366x768 and 1920x1080 when A3TUNES_TEST_PICTURES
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
        for (const auto layout : playlayout::all)
        {
            window->setSize(size.x, size.y);
            window->playLayoutSwitch().select(layout);
            for (int tick = 0; tick < 5; ++tick)
            {
                blocks(44100 / blockSize / 10);
                uitest::pumpFor(35);
            }
            window->refreshTransport();
            picture("play-" + playlayout::word(layout) + "-" + juce::String(size.x) + "x" + juce::String(size.y) + ".png");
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
    window->tabBar().select(tabs::Tab::browse);
    picture("library-page-1920x1080.png");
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
                                                                          {SettingsPanel::Category::separation, "separation"},
                                                                          {SettingsPanel::Category::playback, "playback"}};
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

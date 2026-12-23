// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "ui/DeckEngine.h"
#include "ui/DeckOverview.h"
#include "ui/DeckTempoRow.h"
#include "ui/EditorSession.h"
#include "ui/LibraryList.h"
#include "ui/LoadLock.h"
#include "ui/MainWindow.h"
#include "ui/ShiftKey.h"
#include "ui/TabBar.h"
#include "ui/TunesLook.h"
#include "DeckPlay.h"
#include "MessagePump.h"
#include "TinyA3mkv.h"

#include <EventDocument.h>

#include <gtest/gtest.h>

TEST(LoadLock, RefusesOnlyAPlayingDeckWithoutShift)
{
    for (const auto playing : {false, true})
        for (const auto on : {false, true})
            for (const auto shift : {false, true})
                EXPECT_EQ(loadlock::allows(playing, on, shift), !(playing && on && !shift)) << playing << on << shift;
}

// Load Lock in the window: deck A plays "Four", and every way to load meets the lock.
namespace
{
constexpr int blockSize = 256;

struct LoadLockFlow : ::testing::Test
{
    tiny::TempDir temp;
    juce::File music = temp.dir.getChildFile("music");
    juce::File config = temp.dir.getChildFile("config");
    juce::File four, two;
    std::unique_ptr<MainWindow> window;

    LoadLockFlow()
    {
        music.createDirectory();
        four = song("four", "Four");
        two = song("two", "Two");
        open();
    }

    ~LoadLockFlow() override
    {
        for (int d = 0; d < DeckEngine::decks; ++d)
            player(d).pause();
        window.reset();
    }

    juce::File song(const juce::String& name, const juce::String& title) const
    {
        tiny::Spec spec;
        spec.title = title;
        spec.seconds = 12.0;
        return tiny::write(music, name, spec);
    }

    void open()
    {
        window = std::make_unique<MainWindow>(music, temp.dir.getChildFile("library.json"), SettingsPlace{config, {}, {}, {}});
        window->setSize(1366, 768);
        deckplay::prepare(session(), blockSize);
        window->tabBar().select(tabs::Tab::play);
        ASSERT_TRUE(uitest::pumpUntil([&] { return !window->scanning() && library().rowCount() == 2; }, 10000));
        window->openFileInto(0, four);
        ASSERT_TRUE(loaded(0, four));
    }

    EditorSession& session() { return window->session(); }
    StemDeckPlayer& player(int deck) { return session().decks().deck(deck).player(); }
    LibraryList& library() { return window->library(); }
    bool holds(int deck, const juce::File& file)
    {
        const auto track = session().trackOf(deck);
        return track != nullptr && track->file == file;
    }
    bool loaded(int deck, const juce::File& file)
    {
        return uitest::pumpUntil([&] { return !session().loading() && holds(deck, file) && player(deck).isReady(); });
    }

    int rowOf(const juce::String& title)
    {
        for (int row = 0; row < library().rowCount(); ++row)
            if (library().textAt(row, LibraryList::title) == title)
                return row;
        return -1;
    }

    // The EDIT page's > of deck A.
    juce::TextButton* nextKey()
    {
        for (auto* child : window->getContentComponent()->getChildren())
            if (auto* key = dynamic_cast<juce::TextButton*>(child); key != nullptr && key->getButtonText() == ">")
                return key;
        return nullptr;
    }

    struct Way
    {
        const char* name;
        std::function<void()> load;
    };
    // "Two" onto deck A, by each of the DJ's ways.
    std::vector<Way> ways()
    {
        const auto drop = [this] {
            auto* target = dynamic_cast<juce::DragAndDropTarget*>(window->getContentComponent());
            juce::SparseSet<int> rows;
            rows.addRange({rowOf("Two"), rowOf("Two") + 1});
            target->itemDropped({library().dragDescription(rows), &library(), window->deckOverview(0).getBounds().getCentre()});
        };
        return {{"Return and double click", [this] { library().selectRow(rowOf("Two")); library().openSelected(); }},
                {"LOAD", [this] { library().selectRow(rowOf("Two")); window->tempoRow(0).loadKey().onClick(); }},
                {"> on EDIT", [this] { nextKey()->onClick(); }},
                {"a row dropped", drop},
                {"a file dropped", [this] {
                     dynamic_cast<juce::FileDragAndDropTarget*>(window->getContentComponent())
                         ->filesDropped({two.getFullPathName()}, 12, 12);
                 }}};
    }

    void setLock(bool on)
    {
        window->openSettings();
        window->settingsPanel()->chooseLoadLock(on);
    }
};
} // namespace

TEST_F(LoadLockFlow, APlayingDeckKeepsItsTrack)
{
    player(0).play();
    for (const auto& way : ways())
    {
        window->showStatus({});
        way.load();
        EXPECT_FALSE(session().loading()) << way.name;
        EXPECT_TRUE(holds(0, four)) << way.name;
        EXPECT_TRUE(player(0).isPlaying()) << way.name;
        EXPECT_TRUE(window->status().contains("Deck A plays: SHIFT + LOAD loads anyway")) << way.name << ": " << window->status();
    }
}

TEST_F(LoadLockFlow, ShiftLoadsAndIsUsedUp)
{
    for (const auto& way : ways())
    {
        window->openFileInto(0, four);
        ASSERT_TRUE(loaded(0, four)) << way.name;
        player(0).play();
        window->shiftKey().state().toggle();
        way.load();
        EXPECT_FALSE(window->shiftKey().state().latched()) << "one press uses it up: " << way.name;
        ASSERT_TRUE(loaded(0, two)) << way.name << ": " << window->status();
        EXPECT_FALSE(player(0).isPlaying()) << way.name;
    }
}

TEST_F(LoadLockFlow, APausedDeckLoadsAsBefore)
{
    for (const auto& way : ways())
    {
        window->openFileInto(0, four);
        ASSERT_TRUE(loaded(0, four));
        way.load();
        ASSERT_TRUE(loaded(0, two)) << way.name;
    }
}

TEST_F(LoadLockFlow, AHeldCuePreviewCountsAsPlaying)
{
    window->tempoRow(0).cueKey().setState(juce::Button::buttonDown);
    ASSERT_TRUE(player(0).isPlaying());
    window->openFileInto(0, two);
    EXPECT_FALSE(session().loading());
    window->tempoRow(0).cueKey().setState(juce::Button::buttonNormal);
    window->openFileInto(0, two);
    EXPECT_TRUE(loaded(0, two));
}

TEST_F(LoadLockFlow, ARefusedLoadKeepsTheSelection)
{
    player(0).play();
    window->selectDeck(1);
    window->openFileInto(0, two);
    EXPECT_EQ(session().transport().selected(), 1);
    EXPECT_TRUE(holds(0, four));
}

TEST_F(LoadLockFlow, ARefusedLoadAsksNothingAboutUnsavedEdits)
{
    a3t::Event e;
    e.type = a3t::EventType::setpos;
    e.stem = 0;
    e.beat = 1.0;
    ASSERT_TRUE(window->document()->insertEvent(e).ok());
    ASSERT_TRUE(window->hasUnsavedEdits());
    int asked = 0;
    window->askAboutUnsaved = [&asked](std::function<void(MainWindow::UnsavedChoice)> reply) {
        ++asked;
        reply(MainWindow::UnsavedChoice::discard);
    };
    player(0).play();
    window->openFileInto(0, two);
    EXPECT_EQ(asked, 0);
    window->shiftKey().state().toggle();
    window->openFileInto(0, two);
    EXPECT_EQ(asked, 1) << "SHIFT loads anyway, not past the question";
    EXPECT_TRUE(loaded(0, two));
}

// The load of a standing deck still reads its file when PLAY comes: the track that plays now stays.
TEST_F(LoadLockFlow, ADeckStartedDuringItsLoadKeepsItsTrack)
{
    window->openFileInto(0, two);
    ASSERT_TRUE(session().loading());
    player(0).play();
    ASSERT_TRUE(uitest::pumpUntil([&] { return !session().loading(); }));
    uitest::pumpFor(30);
    EXPECT_TRUE(holds(0, four));
    EXPECT_TRUE(player(0).isPlaying());
    EXPECT_TRUE(window->status().contains("Deck A plays")) << window->status();

    window->shiftKey().state().toggle();
    window->openFileInto(0, two);
    EXPECT_TRUE(loaded(0, two)) << "SHIFT at the press holds for the whole load";
}

TEST_F(LoadLockFlow, OffLoadsOverAPlayingDeckAndIsKept)
{
    setLock(false);
    player(0).play();
    window->openFileInto(0, two);
    EXPECT_TRUE(loaded(0, two));
    EXPECT_FALSE(loadSettings(settingsFileIn(config)).settings.loadLock);
}

TEST_F(LoadLockFlow, TheOtherDecksLoadIsFree)
{
    player(0).play();
    window->openFileInto(1, two);
    EXPECT_TRUE(loaded(1, two));
    EXPECT_TRUE(player(0).isPlaying());
}

TEST_F(LoadLockFlow, TheLoadKeyShowsTheLock)
{
    const auto locked = [this](int deck) {
        window->refreshTransport();
        return (bool)window->tempoRow(deck).loadKey().getProperties()[TunesLook::locked];
    };
    EXPECT_FALSE(locked(0));
    player(0).play();
    EXPECT_TRUE(locked(0));
    EXPECT_TRUE(window->tempoRow(0).loadKey().isEnabled()) << "a press says why";
    EXPECT_FALSE(locked(1)) << "each deck its own";
    window->shiftKey().state().toggle();
    EXPECT_FALSE(locked(0)) << "SHIFT is lit: LOAD loads";
    window->shiftKey().state().toggle();
    setLock(false);
    EXPECT_FALSE(locked(0));
}

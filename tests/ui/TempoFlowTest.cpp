// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "ui/DeckEngine.h"
#include "ui/DeckTempoRow.h"
#include "ui/EditorSession.h"
#include "ui/LibraryList.h"
#include "ui/MainWindow.h"
#include "ui/PlayLayoutSwitch.h"
#include "ui/Settings.h"
#include "ui/ShotKeys.h"
#include "ui/TabBar.h"
#include "DeckPlay.h"
#include "MessagePump.h"
#include "TinyA3mkv.h"

#include <gtest/gtest.h>

// The decks' tempo rows in the window (plan tunes-tempo-sync-master): where they stand, what they do to
// their deck's player, and what settings.json keeps of them.
namespace
{
constexpr int blockSize = 256;

struct TempoFlow : ::testing::Test
{
    tiny::TempDir temp;
    juce::File music = temp.dir.getChildFile("music");
    juce::File config = temp.dir.getChildFile("config");
    juce::File four, two, gridless;
    std::unique_ptr<MainWindow> window;

    TempoFlow()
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

    ~TempoFlow() override { close(); }

    void open()
    {
        window = std::make_unique<MainWindow>(music, temp.dir.getChildFile("library.json"), SettingsPlace{config, {}, {}, {}});
        window->setSize(1366, 768);
        deckplay::prepare(session(), blockSize);
        window->askAboutUnsaved = [](std::function<void(MainWindow::UnsavedChoice)> reply) {
            reply(MainWindow::UnsavedChoice::discard);
        };
        window->tabBar().select(tabs::Tab::play);
        window->playLayoutSwitch().select(PlayLayout::decks);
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
    DeckTempoRow& row(int deck) { return window->tempoRow(deck); }

    bool loads(int deck, const juce::File& file)
    {
        window->openFileInto(deck, file);
        return uitest::pumpUntil([&] {
            const auto track = session().trackOf(deck);
            return track != nullptr && track->file == file && !session().loading() && player(deck).isReady();
        });
    }

    void click(juce::Button& key)
    {
        key.triggerClick();
        uitest::pumpFor(20);
    }
};
} // namespace

// DECKS: each deck's tempo row right under its event keys, as wide; SPLIT, BROWSE and EDIT show none (the
// library or the editor takes the room, as for the event keys).
TEST_F(TempoFlow, TheRowsStandUnderTheEventKeysInDecksOnly)
{
    for (const auto size : {juce::Point<int>{1366, 768}, juce::Point<int>{1920, 1080}})
    {
        window->setSize(size.x, size.y);
        window->playLayoutSwitch().select(PlayLayout::decks);
        for (int d = 0; d < DeckEngine::decks; ++d)
        {
            ASSERT_TRUE(row(d).isVisible()) << size.x;
            EXPECT_GT(row(d).getY(), window->shotKeys(d).getBottom() - 1) << size.x;
            EXPECT_EQ(row(d).getX(), window->shotKeys(d).getX()) << size.x;
            EXPECT_EQ(row(d).getWidth(), window->shotKeys(d).getWidth()) << size.x;
        }
        for (const auto layout : {PlayLayout::split, PlayLayout::browse})
        {
            window->playLayoutSwitch().select(layout);
            for (int d = 0; d < DeckEngine::decks; ++d)
                EXPECT_FALSE(row(d).isVisible()) << playlayout::word(layout);
        }
    }
    window->playLayoutSwitch().select(PlayLayout::decks);
    window->tabBar().select(tabs::Tab::edit);
    for (int d = 0; d < DeckEngine::decks; ++d)
        EXPECT_FALSE(row(d).isVisible()) << "EDIT";
}

// A deck's fader plays that deck's tempo, and only that deck's; the readout reads its BPM.
TEST_F(TempoFlow, TheFaderPlaysItsOwnDecksTempo)
{
    ASSERT_TRUE(loads(0, four));
    ASSERT_TRUE(loads(1, two));
    row(0).fader().setValue(0.5, juce::sendNotificationSync);
    EXPECT_DOUBLE_EQ(player(0).getSpeed(), 1.04);
    EXPECT_DOUBLE_EQ(player(1).getSpeed(), 1.0) << "the other deck untouched";
    window->refreshTransport();
    EXPECT_EQ(row(0).bpmReadout(), "124.8 BPM") << "the tiny sets' grid is 120 BPM";
    EXPECT_EQ(row(0).percentReadout(), "+4.0%");
    click(row(0).resetKey());
    EXPECT_DOUBLE_EQ(player(0).getSpeed(), 1.0);
}

// KEY is on at first on both decks' players; a press turns its deck's off and is kept, as is the range,
// for both rows at the next start.
TEST_F(TempoFlow, KeyIsOnAtFirstAndKeyAndRangeAreKeptForTheNextStart)
{
    for (int d = 0; d < DeckEngine::decks; ++d)
    {
        EXPECT_TRUE(row(d).keyLocked()) << d;
        EXPECT_TRUE(player(d).isKeyLocked()) << d;
    }
    click(row(1).keyLockKey());
    EXPECT_FALSE(player(1).isKeyLocked());
    EXPECT_TRUE(player(0).isKeyLocked()) << "only that deck";
    click(row(0).rangeKey());
    const auto saved = loadSettings(settingsFileIn(config));
    EXPECT_FALSE(saved.settings.keyLock) << saved.problem;
    EXPECT_EQ(saved.settings.tempoRange, tempo::Range::middle);
    close();
    open();
    for (int d = 0; d < DeckEngine::decks; ++d)
    {
        EXPECT_FALSE(row(d).keyLocked()) << d;
        EXPECT_FALSE(player(d).isKeyLocked()) << d;
        EXPECT_EQ(row(d).model().range(), tempo::Range::middle) << d;
    }
}

// A new track starts at 0 % (decided 2026-12-09).
TEST_F(TempoFlow, ANewTrackStartsAtZero)
{
    ASSERT_TRUE(loads(0, four));
    row(0).fader().setValue(-0.5, juce::sendNotificationSync);
    ASSERT_DOUBLE_EQ(player(0).getSpeed(), 0.96);
    ASSERT_TRUE(loads(0, two));
    ASSERT_TRUE(uitest::pumpUntil([&] { return player(0).getSpeed() == 1.0; }));
    EXPECT_DOUBLE_EQ(row(0).model().ratio(), 1.0);
    EXPECT_DOUBLE_EQ(row(0).fader().getValue(), 0.0);
}

// Step 1: SYNC and MASTER are there, dimmed, and say that they come with the next step.
TEST_F(TempoFlow, SyncAndMasterWaitForTheNextStep)
{
    window->refreshTransport();
    for (int d = 0; d < DeckEngine::decks; ++d)
        for (auto* key : {&row(d).syncKey(), &row(d).masterKey()})
        {
            EXPECT_FALSE(key->isEnabled()) << key->getButtonText();
            EXPECT_TRUE(key->getTooltip().contains("next step")) << key->getTooltip();
        }
}

// Pictures of PLAY, DECKS with the tempo rows, at 1366x768 and 1920x1080, into A3TUNES_TEST_PICTURES; the
// sets A3TUNES_TEST_SET_A and _B (copies of real sets), the library A3TUNES_TEST_LIBRARY.
TEST_F(TempoFlow, PicturesWhenAsked)
{
    const auto folder = juce::SystemStats::getEnvironmentVariable("A3TUNES_TEST_PICTURES", {});
    if (folder.isEmpty())
        GTEST_SKIP() << "A3TUNES_TEST_PICTURES is not set";
    const auto libraryDir = juce::SystemStats::getEnvironmentVariable("A3TUNES_TEST_LIBRARY", music.getFullPathName());
    close();
    window = std::make_unique<MainWindow>(juce::File(libraryDir), temp.dir.getChildFile("pictures-library.json"),
                                          SettingsPlace{temp.dir.getChildFile("pictures-config"), {}, {}, {}});
    deckplay::prepare(session(), blockSize);
    ASSERT_TRUE(uitest::pumpUntil([&] { return !window->scanning(); }, 120000));
    const auto setA = juce::File(juce::SystemStats::getEnvironmentVariable("A3TUNES_TEST_SET_A", four.getFullPathName()));
    const auto setB = juce::File(juce::SystemStats::getEnvironmentVariable("A3TUNES_TEST_SET_B", two.getFullPathName()));
    window->setSize(1920, 1080);
    const auto loadInto = [&](int deck, const juce::File& file) {
        window->openFileInto(deck, file);
        return uitest::pumpUntil([&] {
            const auto track = session().trackOf(deck);
            return track != nullptr && track->file == file && !session().loading() && player(deck).isReady();
        }, 120000);
    };
    ASSERT_TRUE(loadInto(0, setA));
    ASSERT_TRUE(loadInto(1, setB));
    window->tabBar().select(tabs::Tab::play);
    window->playLayoutSwitch().select(PlayLayout::decks);
    const auto settle = [&] {
        juce::AudioBuffer<float> buffer(2, blockSize);
        for (int tick = 0; tick < 8; ++tick)
        {
            for (int b = 0; b < 44100 / blockSize / 20; ++b)
                session().decks().getNextAudioBlock(juce::AudioSourceChannelInfo(buffer));
            uitest::pumpFor(35);
        }
        window->refreshTransport();
    };
    const auto pictures = [&](const juce::String& state) {
        for (const auto size : {juce::Point<int>{1366, 768}, juce::Point<int>{1920, 1080}})
        {
            window->setSize(size.x, size.y);
            settle();
            auto* content = window->getContentComponent();
            const auto image = content->createComponentSnapshot(content->getLocalBounds());
            const auto out = juce::File(folder).getChildFile("play-decks-" + state + "-" + juce::String(size.x) + "x"
                                                             + juce::String(size.y) + ".png");
            out.deleteFile();
            juce::FileOutputStream stream(out);
            ASSERT_TRUE(stream.openedOk());
            EXPECT_TRUE(juce::PNGImageFormat().writeImageToStream(image, stream));
        }
    };
    player(0).setPosition(62.9);
    player(1).setPosition(77.9);
    player(0).play();
    player(1).play();
    pictures("tempo-zero");

    click(row(0).rangeKey()); // ±16
    row(0).fader().setValue(6.0 / 16.0, juce::sendNotificationSync);
    click(row(1).rangeKey());
    click(row(1).rangeKey()); // ±50
    row(1).fader().setValue(-20.0 / 50.0, juce::sendNotificationSync);
    pictures("ranges-16-50");

    for (int d = 0; d < DeckEngine::decks; ++d)
        player(d).pause();
}

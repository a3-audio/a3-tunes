// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "ui/DeckEngine.h"
#include "ui/DeckHeader.h"
#include "ui/DeckTempoRow.h"
#include "ui/EditorSession.h"
#include "ui/HotCuePads.h"
#include "ui/MainWindow.h"
#include "ui/Palette.h"
#include "ui/Quantize.h"
#include "ui/TabBar.h"
#include "ui/TunesLook.h"
#include "DeckPlay.h"
#include "MessagePump.h"
#include "TinyA3mkv.h"

#include <gtest/gtest.h>

// CUE and PLAY in the window: the screen's keys, the keyboard's X and QUANTIZE reach the decks (a CDJ's rule is
// DeckCommandsTest's and a3-deck's).
namespace
{
constexpr int blockSize = 256;
constexpr double nearCue = 0.010;

struct CuePlayFlow : ::testing::Test
{
    tiny::TempDir temp;
    juce::File music = temp.dir.getChildFile("music");
    juce::File file;
    std::unique_ptr<MainWindow> window;

    CuePlayFlow()
    {
        music.createDirectory();
        tiny::Spec spec; // 120 BPM, first beat at 0.5 s
        spec.title = "Track";
        spec.seconds = 20.0;
        file = tiny::write(music, "track", spec);
        window = std::make_unique<MainWindow>(music, temp.dir.getChildFile("library.json"),
                                              SettingsPlace{temp.dir.getChildFile("config"), {}, {}, {}});
        window->setSize(1366, 768);
        deckplay::prepare(session(), blockSize);
        window->tabBar().select(tabs::Tab::play);
        load(1);
        load(0);
    }

    ~CuePlayFlow() override
    {
        for (int d = 0; d < DeckEngine::decks; ++d)
            player(d).pause();
        window.reset();
    }

    EditorSession& session() { return window->session(); }
    StemDeckPlayer& player(int deck) { return session().decks().deck(deck).player(); }
    juce::TextButton& cueKey(int deck) { return window->tempoRow(deck).cueKey(); }
    juce::TextButton& playKey(int deck) { return window->tempoRow(deck).playKey(); }

    void load(int deck)
    {
        window->openFileInto(deck, file);
        ASSERT_TRUE(uitest::pumpUntil([&] {
            return !session().loading() && session().trackOf(deck) != nullptr && player(deck).isReady();
        }));
    }

    void standAtTheCue(int deck, double seconds)
    {
        window->quantize().setOn(false);
        player(deck).setPosition(seconds);
        window->deckHeader(deck).pressCue();
        ASSERT_NEAR(player(deck).getCuePoint(), seconds, 1e-3);
    }

    static juce::KeyPress keyX() { return juce::KeyPress('X', juce::ModifierKeys(), 'x'); }
};
} // namespace

// The player's own QUANTIZE is on from its start, so CUE snapped with the window's off.
TEST_F(CuePlayFlow, CueSnapsOnlyWithQuantize)
{
    for (int deck = 0; deck < DeckEngine::decks; ++deck)
    {
        window->quantize().setOn(false);
        player(deck).setPosition(3.2);
        window->deckHeader(deck).pressCue();
        EXPECT_NEAR(player(deck).getCuePoint(), 3.2, 1e-3) << "off: where the playhead stands, deck " << deck;
        EXPECT_NEAR(player(deck).getPosition(), 3.2, 1e-3);

        window->quantize().setOn(true);
        player(deck).setPosition(5.2);
        window->deckHeader(deck).pressCue();
        EXPECT_NEAR(player(deck).getCuePoint(), 5.0, 1e-3) << "on: the nearest beat, deck " << deck;
        EXPECT_NEAR(player(deck).getPosition(), 5.0, 1e-3) << "and the playhead goes with it";
    }
}

TEST_F(CuePlayFlow, QuantizeOffHoldsForTheNextTrackToo)
{
    window->quantize().setOn(false);
    load(0);
    player(0).setPosition(3.2);
    window->deckHeader(0).pressCue();
    EXPECT_NEAR(player(0).getCuePoint(), 3.2, 1e-3);
}

TEST_F(CuePlayFlow, TheCueKeyHeldPreviewsAndAPageChangeLetsItGo)
{
    standAtTheCue(0, 3.0);
    cueKey(0).setState(juce::Button::buttonDown);
    EXPECT_TRUE(player(0).isPlaying());
    EXPECT_EQ(playKey(0).getButtonText(), "PLAY") << "PLAY would still start it";
    cueKey(0).setState(juce::Button::buttonNormal);
    EXPECT_FALSE(player(0).isPlaying());
    EXPECT_NEAR(player(0).getPosition(), 3.0, nearCue);

    cueKey(0).setState(juce::Button::buttonDown);
    ASSERT_TRUE(player(0).isPlaying());
    window->tabBar().select(tabs::Tab::edit);
    EXPECT_FALSE(player(0).isPlaying()) << "no release would come from a key no longer shown";
}

TEST_F(CuePlayFlow, XHoldsTheSelectedDecksCue)
{
    standAtTheCue(0, 3.0);
    standAtTheCue(1, 4.0);
    window->selectDeck(0);
    EXPECT_TRUE(window->keyPressedInContent(keyX()));
    EXPECT_TRUE(window->keyPressedInContent(keyX())) << "the keyboard's repeat is taken";
    EXPECT_TRUE(player(0).isPlaying());
    EXPECT_FALSE(player(1).isPlaying());
    window->selectDeck(1);
    window->keysReleasedInContent();
    EXPECT_FALSE(player(0).isPlaying()) << "the release is the deck's that was pressed";
    EXPECT_NEAR(player(0).getPosition(), 3.0, nearCue);
    EXPECT_NEAR(player(1).getPosition(), 4.0, nearCue);
}

TEST_F(CuePlayFlow, SpaceWhileXIsHeldPlaysOn)
{
    standAtTheCue(0, 3.0);
    window->selectDeck(0);
    window->keyPressedInContent(keyX());
    window->keyPressedInContent(juce::KeyPress(juce::KeyPress::spaceKey));
    window->keysReleasedInContent();
    EXPECT_TRUE(player(0).isPlaying());
}

// A window without the keyboard hears no key go up: a held preview would play on for good.
TEST_F(CuePlayFlow, TheWindowLosingTheKeyboardIsARelease)
{
    standAtTheCue(0, 3.0);
    window->selectDeck(0);
    window->keyPressedInContent(keyX());
    ASSERT_TRUE(player(0).isPlaying());
    ASSERT_FALSE(window->isActiveWindow());
    window->activeWindowStatusChanged();
    EXPECT_FALSE(player(0).isPlaying());
    EXPECT_NEAR(player(0).getPosition(), 3.0, nearCue);
}

TEST_F(CuePlayFlow, AHotCuePressedWhileCueIsHeldPlaysOn)
{
    window->quantize().setOn(false);
    player(0).setPosition(8.0);
    window->hotCuePads(0).pressPad(0);
    standAtTheCue(0, 3.0);
    window->deckHeader(0).onCue(true);
    window->hotCuePads(0).pressPad(0);
    window->deckHeader(0).onCue(false);
    EXPECT_TRUE(player(0).isPlaying());
    EXPECT_NEAR(player(0).getPosition(), 8.0, nearCue);
}

// The keys as the page paints them; then the block CUE, PLAY, LOAD, SYNC in the blink's states, as pictures into
// A3TUNES_TEST_PICTURES when it is set.
TEST_F(CuePlayFlow, ThePagePaintsTheBlinkStates)
{
    using State = std::pair<const char*, std::function<void()>>;
    const auto litOf = [&](juce::TextButton& key) {
        return key.getToggleState() && !(bool)key.getProperties()[TunesLook::blinkDark];
    };
    const auto block = [&](int deck) {
        auto& row = window->tempoRow(deck);
        auto area = row.syncKey().getBounds().getUnion(row.masterKey().getBounds()).getUnion(row.loadKey().getBounds());
        area = window->getContentComponent()->getLocalArea(&row, area.expanded(6));
        return window->getContentComponent()->createComponentSnapshot(area, true, 3.0f);
    };
    const auto faceOf = [&](juce::TextButton& key) {
        const auto image = key.getParentComponent()->createComponentSnapshot(key.getBounds());
        return image.getPixelAt(8, image.getHeight() / 2);
    };
    const auto waitForBeat = [&](bool on) { // both decks stand: A's own 120 BPM from the clock
        return uitest::pumpUntil([&] {
            window->refreshTransport();
            return litOf(playKey(0)) == on;
        });
    };
    standAtTheCue(0, 3.0);
    standAtTheCue(1, 3.0);
    const std::vector<State> states{
        {"1-paused-away-from-the-cue-beat-on", [&] { player(0).setPosition(6.0); ASSERT_TRUE(waitForBeat(true)); }},
        {"2-paused-away-from-the-cue-beat-off", [&] { player(0).setPosition(6.0); ASSERT_TRUE(waitForBeat(false)); }},
        {"3-paused-at-the-cue-beat-off", [&] { player(0).setPosition(3.0); ASSERT_TRUE(waitForBeat(false)); }},
        {"4-playing", [&] { player(0).play(); window->refreshTransport(); }}};
    const juce::Colour none;
    const std::vector<std::pair<juce::Colour, juce::Colour>> faces{ // PLAY's, CUE's
        {palette::play, palette::cue}, {none, none}, {none, palette::cue}, {palette::play, none}};
    const auto folder = juce::SystemStats::getEnvironmentVariable("A3TUNES_TEST_PICTURES", {});
    std::vector<juce::Image> pictures;
    for (size_t s = 0; s < states.size(); ++s)
    {
        states[s].second();
        const auto expectFace = [&](juce::TextButton& key, juce::Colour colour) {
            const auto face = faceOf(key);
            if (colour == none)
                EXPECT_LT(face.getSaturation(), 0.2f) << states[s].first << ", " << key.getName();
            else
            {
                EXPECT_GT(face.getSaturation(), 0.45f) << states[s].first << ", " << key.getName();
                EXPECT_NEAR(face.getHue(), colour.getHue(), 0.04f) << states[s].first << ", " << key.getName();
            }
        };
        expectFace(playKey(0), faces[s].first);
        expectFace(cueKey(0), faces[s].second);
        pictures.push_back(block(0));
    }
    EXPECT_EQ(playKey(0).findColour(juce::TextButton::buttonOnColourId), playKey(1).findColour(juce::TextButton::buttonOnColourId));
    EXPECT_EQ(cueKey(0).findColour(juce::TextButton::buttonOnColourId), cueKey(1).findColour(juce::TextButton::buttonOnColourId));
    if (folder.isEmpty())
        return;
    const auto width = pictures[0].getWidth(), height = pictures[0].getHeight(), gap = 24, caption = 40;
    juce::Image sheet(juce::Image::ARGB, (int)pictures.size() * (width + gap) + gap, height + caption + gap, true);
    {
        juce::Graphics g(sheet);
        g.fillAll(palette::background);
        g.setFont(juce::FontOptions(20.0f));
        for (size_t p = 0; p < pictures.size(); ++p)
        {
            const auto x = gap + (int)p * (width + gap);
            g.setColour(palette::text);
            g.drawFittedText(juce::String(states[p].first).replaceCharacter('-', ' '), x, 0, width, caption,
                             juce::Justification::centredLeft, 1);
            g.drawImageAt(pictures[p], x, caption);
        }
    }
    const auto out = juce::File(folder).getChildFile("cue-play-lamps.png");
    out.deleteFile();
    juce::FileOutputStream stream(out);
    ASSERT_TRUE(stream.openedOk());
    EXPECT_TRUE(juce::PNGImageFormat().writeImageToStream(sheet, stream));
}

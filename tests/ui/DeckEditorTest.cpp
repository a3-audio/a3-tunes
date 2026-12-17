// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "ui/DeckEngine.h"
#include "ui/EditorSession.h"
#include "ui/MainWindow.h"
#include "ui/TransportBar.h"
#include "DeckPlay.h"
#include "MessagePump.h"
#include "TinyA3mkv.h"

#include <EventDocument.h>

#include <gtest/gtest.h>

// The window plays the shown document through the selected deck (S3; until then SpatialPreviewTest's
// PreviewWindow tests): it publishes the document to the deck's one-shot engine, the transport's
// 3D key switches it, its mode key holds the stems (FULL) or not (DECK), original mode plays plain.
namespace
{
constexpr int blockSize = 256;
constexpr int blocksPerSecond = 44100 / blockSize;

a3t::Event setpos(int stem, double beat, double azimuth)
{
    a3t::Event e;
    e.type = a3t::EventType::setpos;
    e.stem = stem;
    e.beat = beat;
    e.azimuth = azimuth;
    return e;
}

bool openFixture(MainWindow& window, const juce::File& file)
{
    window.openFile(file);
    return uitest::pumpUntil([&] { return window.session().track() != nullptr && !window.session().loading(); });
}

float azimuthHeard(MainWindow& window, int stem)
{
    return window.session().transport().deck().spatialPorts().deckSpatial()->controls().azimuth[(size_t)stem].load();
}

void blocks(MainWindow& window, int count)
{
    juce::AudioBuffer<float> buffer(2, blockSize);
    for (int b = 0; b < count; ++b)
        window.session().decks().getNextAudioBlock(juce::AudioSourceChannelInfo(buffer));
}
} // namespace

TEST(DeckEditor, TheWindowPlaysTheEditedStemsThroughTheDeck)
{
    tiny::TempDir temp;
    tiny::Spec spec;
    spec.seconds = 4.0;
    spec.events = {setpos(0, 0.0, 90.0)}; // grid: first beat at 0.5 s
    const auto file = tiny::write(temp.dir, "moved", spec);
    MainWindow window({}, temp.dir.getChildFile("index.json"));
    ASSERT_TRUE(openFixture(window, file)) << window.status();

    auto& transport = window.session().transport();
    ASSERT_EQ(window.session().decks().spatialProblem(), juce::String()) << window.status();
    deckplay::prepare(window.session(), blockSize);
    ASSERT_TRUE(deckplay::ready(window.session()));
    EXPECT_TRUE(window.transport().showsPreviewOn()) << "on by default";
    window.transport().pressPlayPause();
    EXPECT_TRUE(transport.previewHeard());
    blocks(window, blocksPerSecond); // past the first beat
    EXPECT_NEAR(azimuthHeard(window, 0), 90.0f, 1e-3f) << "the file's setpos";

    auto* document = window.document();
    ASSERT_NE(document, nullptr);
    const auto seeks = transport.seekCount();
    ASSERT_TRUE(document->replaceEvent(0, setpos(0, 0.0, -30.0)).ok());
    blocks(window, 1);
    EXPECT_NEAR(azimuthHeard(window, 0), -30.0f, 1e-3f) << "an edit is heard";
    EXPECT_TRUE(window.keyPressedInContent(juce::KeyPress('z', juce::ModifierKeys::commandModifier, 0)));
    blocks(window, 1);
    EXPECT_NEAR(azimuthHeard(window, 0), 90.0f, 1e-3f) << "and its undo";
    EXPECT_TRUE(transport.playing()) << "an edit does not stop the deck";
    EXPECT_EQ(transport.seekCount(), seeks) << "nor move it";

    window.transport().pressPreview();
    EXPECT_FALSE(transport.previewOn());
    EXPECT_FALSE(transport.previewHeard());
    window.transport().pressPreview();
    EXPECT_TRUE(transport.previewHeard());

    window.transport().pressMode(StripMode::original);
    ASSERT_TRUE(uitest::pumpUntil([&] { return window.session().playingMode() == StripMode::original; }));
    // The deck switches sets once the original is decoded, at a block: from that block on it plays plain.
    ASSERT_TRUE(uitest::pumpUntil([&] {
        blocks(window, 1);
        return transport.deck().player().switches() > 0;
    }));
    EXPECT_FALSE(transport.previewHeard()) << "the original plays plain";
    window.refreshTransport();
    EXPECT_FALSE(window.transport().previewEnabled()) << "the button says it does not apply";
    transport.pause();
}

TEST(DeckEditor, TheModeKeySwitchesFullAndDeck)
{
    tiny::TempDir temp;
    tiny::Spec spec;
    spec.seconds = 3.0;
    spec.events = {setpos(0, 0.0, 90.0)};
    const auto file = tiny::write(temp.dir, "modes", spec);
    MainWindow window({}, temp.dir.getChildFile("index.json"));
    ASSERT_TRUE(openFixture(window, file)) << window.status();
    auto& decks = window.session().decks();

    EXPECT_EQ(window.transport().shownPreviewMode(), PreviewMode::full) << "FULL by default";
    EXPECT_TRUE(decks.envelopeHeld());
    window.transport().pressPreviewMode();
    EXPECT_EQ(window.transport().shownPreviewMode(), PreviewMode::deck);
    EXPECT_FALSE(decks.envelopeHeld());
    EXPECT_FALSE(decks.deck(1).spatialPorts().envelopeHeld()) << "both decks";
    window.transport().pressPreviewMode();
    EXPECT_TRUE(decks.envelopeHeld());
    EXPECT_TRUE(window.transport().previewModeEnabled());
    window.transport().pressMode(StripMode::original);
    ASSERT_TRUE(uitest::pumpUntil([&] { return window.session().playingMode() == StripMode::original; }));
    window.refreshTransport();
    EXPECT_FALSE(window.transport().previewModeEnabled()) << "greyed with the 3D key";
}

TEST(DeckEditor, TheShownFilesShotsFireOnPlay)
{
    tiny::TempDir temp;
    tiny::Spec spec;
    spec.seconds = 4.0;
    auto event = tiny::shot(0, 1.0); // grid: first beat at 0.5 s, so beat 1 is at 1 s
    event.bars = 1.0;
    spec.events = {event};
    const auto file = tiny::write(temp.dir, "shots", spec);
    MainWindow window({}, temp.dir.getChildFile("index.json"));
    ASSERT_TRUE(openFixture(window, file)) << window.status();
    deckplay::prepare(window.session(), blockSize);
    ASSERT_TRUE(deckplay::ready(window.session()));
    window.transport().pressPlayPause();
    auto& motion = window.session().transport().deck().spatialPorts().motion();
    int running = 0;
    for (int b = 0; b < 2 * blocksPerSecond; ++b)
    {
        blocks(window, 1);
        running += motion.stemState(0) == motionlite::PadState::running ? 1 : 0;
    }
    window.session().transport().pause();
    EXPECT_GT(running, 0) << "the file's shot played";
}

// A mode switch reloads the deck, which takes its own events with the set; the window's edits go
// again, so an edit made before the switch is still heard after it.
TEST(DeckEditor, AnEditSurvivesTheModeSwitch)
{
    tiny::TempDir temp;
    tiny::Spec spec;
    spec.seconds = 4.0;
    spec.events = {setpos(0, 0.0, 90.0)};
    const auto file = tiny::write(temp.dir, "kept", spec);
    MainWindow window({}, temp.dir.getChildFile("index.json"));
    ASSERT_TRUE(openFixture(window, file)) << window.status();
    deckplay::prepare(window.session(), blockSize);
    ASSERT_TRUE(window.document()->replaceEvent(0, setpos(0, 0.0, -45.0)).ok());
    window.transport().pressMode(StripMode::original);
    window.transport().pressMode(StripMode::stems);
    ASSERT_TRUE(uitest::pumpUntil([&] { return window.session().playingMode() == StripMode::stems; }));
    ASSERT_TRUE(deckplay::ready(window.session()));
    window.transport().pressPlayPause();
    blocks(window, blocksPerSecond);
    EXPECT_NEAR(azimuthHeard(window, 0), -45.0f, 1e-3f) << "the edited setpos, not the file's";
    window.session().transport().pause();
}

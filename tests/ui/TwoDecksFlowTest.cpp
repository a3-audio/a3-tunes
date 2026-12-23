// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "EventPanel.h"
#include "ui/DeckEngine.h"
#include "ui/DeckOverview.h"
#include "ui/DeckTempoRow.h"
#include "ui/DualView.h"
#include "ui/SphereBlobs.h"
#include "ui/DeckHeader.h"
#include "ui/EditorSession.h"
#include "ui/HotCuePads.h"
#include "ui/LibraryList.h"
#include "ui/MainWindow.h"
#include "ui/EventTile.h"
#include "ui/MixerPanel.h"
#include "ui/Palette.h"
#include "ui/Quantize.h"
#include "ui/ShotKeys.h"
#include "ui/StemLanes.h"
#include "ui/TabBar.h"
#include "ui/TransportBar.h"
#include "ui/WaveformStrip.h"
#include "DeckPlay.h"
#include "MessagePump.h"
#include "TinyA3mkv.h"

#include <DeckMotion.h>
#include <EventDocument.h>
#include <SphereView.h>

#include <gtest/gtest.h>

#include <cstdio>

// The PLAY page with two decks (S3): a header for A and B, the selected deck marked, the strip and
// the editor on the selected one, each deck's LOAD key on the library page; each deck touched only by
// its own controls (Review Focus 3, 4, 6).
namespace
{
constexpr int blockSize = 256;
constexpr int blocksPerSecond = 44100 / blockSize;

struct TwoDecksFlow : ::testing::Test
{
    tiny::TempDir temp;
    juce::File music = temp.dir.getChildFile("music");
    juce::File four, two;
    std::unique_ptr<MainWindow> window;

    TwoDecksFlow()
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
        window = std::make_unique<MainWindow>(music, temp.dir.getChildFile("library.json"));
        deckplay::prepare(session(), blockSize);
    }

    ~TwoDecksFlow() override
    {
        for (int d = 0; d < DeckEngine::decks; ++d)
            session().decks().deck(d).player().pause();
    }

    EditorSession& session() { return window->session(); }
    StemDeckPlayer& player(int deck) { return session().decks().deck(deck).player(); }

    bool loads(int deck, const juce::File& file)
    {
        window->openFileInto(deck, file);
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

    float azimuthHeard(int deck, int stem)
    {
        return session().decks().deck(deck).spatialPorts().deckSpatial()->controls().azimuth[(size_t)stem].load();
    }

    static a3t::Event setpos(int stem, double beat, double azimuth)
    {
        a3t::Event e;
        e.type = a3t::EventType::setpos;
        e.stem = stem;
        e.beat = beat;
        e.azimuth = azimuth;
        return e;
    }
};
} // namespace

TEST_F(TwoDecksFlow, HeadersForAAndB)
{
    EXPECT_EQ(window->deckHeader(0).letterText(), "A");
    EXPECT_EQ(window->deckHeader(1).letterText(), "B");
    EXPECT_TRUE(window->deckHeader(0).selected()) << "A is selected at start";
    EXPECT_FALSE(window->deckHeader(1).selected());
    EXPECT_EQ(window->deckHeader(1).titleText(), "empty");

    ASSERT_TRUE(loads(0, four));
    window->refreshTransport();
    EXPECT_TRUE(window->deckHeader(0).isVisible()) << "on the PLAY page";
    EXPECT_EQ(window->deckHeader(0).titleText(), "Four");
    EXPECT_EQ(window->deckHeader(0).timeText(), "-0:06.0") << "the whole track to go";
    EXPECT_EQ(window->deckHeader(0).sideTimeText(), "0:00.0");
    EXPECT_EQ(window->deckHeader(0).barShown(), "bar 1.1") << "the title bar's bar, from the grid";
    EXPECT_EQ(window->deckHeader(0).tempoText(), "120.0 BPM  0.0%") << "the file's grid and the fader's 0 %";
    const auto deckA = window->deckHeader(0).getBounds(), deckB = window->deckHeader(1).getBounds();
    EXPECT_EQ(deckA.getY(), deckB.getY()) << "side by side across the top";
    EXPECT_LT(deckA.getRight(), deckB.getX() + 1);
    EXPECT_LT(deckA.getBottom(), window->dualStrip(0).getBoundsInParent().getY() + 1) << "above the deck's strip";
}

TEST_F(TwoDecksFlow, ClickingAHeaderSelectsIt)
{
    window->deckHeader(1).pressSelect();
    EXPECT_EQ(session().transport().selected(), 1);
    EXPECT_TRUE(window->deckHeader(1).selected());
    EXPECT_FALSE(window->deckHeader(0).selected());
    window->deckHeader(0).clickAt({10.0f, 5.0f});
    EXPECT_EQ(session().transport().selected(), 0);
}

TEST_F(TwoDecksFlow, TheStripAndTheEditorFollowTheSelection)
{
    ASSERT_TRUE(loads(0, four));
    ASSERT_TRUE(loads(1, two));
    EXPECT_EQ(session().transport().selected(), 1) << "a load shows its deck";
    EXPECT_EQ(window->strip().rowCount(), 2);
    auto* documentB = window->document();

    window->selectDeck(0);
    EXPECT_EQ(session().track()->file, four);
    EXPECT_EQ(window->strip().rowCount(), 4);
    ASSERT_NE(window->document(), nullptr);
    EXPECT_NE(window->document(), documentB) << "each deck has its own document";

    window->selectDeck(1);
    EXPECT_EQ(window->document(), documentB) << "and keeps it while the other is shown";
    EXPECT_EQ(window->strip().rowCount(), 2);
}

TEST_F(TwoDecksFlow, LoadAAndLoadBLoadThatDeck)
{
    ASSERT_TRUE(uitest::pumpUntil([&] { return !window->scanning() && window->library().rowCount() == 2; }, 10000));
    window->library().sortBy(LibraryList::title, true);
    ASSERT_EQ(window->library().textAt(0, LibraryList::title), "Four");
    window->library().selectRow(1);
    window->library().pressLoad(1);
    ASSERT_TRUE(uitest::pumpUntil([&] { return session().trackOf(1) != nullptr && !session().loading(); }));
    EXPECT_EQ(session().trackOf(1)->file, two);
    EXPECT_EQ(session().trackOf(0), nullptr) << "A untouched";
    window->library().selectRow(0);
    window->library().pressLoad(0);
    ASSERT_TRUE(uitest::pumpUntil([&] { return session().trackOf(0) != nullptr && !session().loading(); }));
    EXPECT_EQ(session().trackOf(0)->file, four);
    EXPECT_EQ(session().trackOf(1)->file, two);
}

// Review Focus 3: the same file on both decks plays on both.
TEST_F(TwoDecksFlow, TheSameTrackInBothDecks)
{
    ASSERT_TRUE(loads(0, four));
    ASSERT_TRUE(loads(1, four));
    player(0).play();
    player(1).setPosition(2.0);
    player(1).play();
    blocks(blocksPerSecond / 2);
    EXPECT_NEAR(player(0).getPosition(), 0.5, 0.02);
    EXPECT_NEAR(player(1).getPosition(), 2.5, 0.02);
}

// Review Focus 3: a load on one deck does not stop or move the other.
TEST_F(TwoDecksFlow, ALoadDoesNotStopTheOtherDeck)
{
    ASSERT_TRUE(loads(0, four));
    player(0).play();
    blocks(8);
    const auto seeks = player(0).seeks();
    window->openFileInto(1, two);
    int rendered = 0;
    ASSERT_TRUE(uitest::pumpUntil([&] {
        blocks(1);
        ++rendered;
        return session().trackOf(1) != nullptr && !session().loading() && player(1).isReady();
    }));
    EXPECT_TRUE(player(0).isPlaying()) << "A plays on";
    EXPECT_EQ(player(0).seeks(), seeks) << "and was not moved";
    EXPECT_NEAR(player(0).getPosition(), (8 + rendered) * blockSize / 44100.0, 0.01);
    EXPECT_FALSE(player(1).isPlaying()) << "B waits for its PLAY";
}

// Review Focus 4: the window's keys act on the selected deck, the other only by its own header.
TEST_F(TwoDecksFlow, KeysActOnTheSelectedDeck)
{
    ASSERT_TRUE(loads(0, four));
    ASSERT_TRUE(loads(1, two));
    window->selectDeck(1);
    EXPECT_TRUE(window->keyPressedInContent(juce::KeyPress(juce::KeyPress::spaceKey)));
    EXPECT_TRUE(player(1).isPlaying()) << "Space plays the selected deck";
    EXPECT_FALSE(player(0).isPlaying());
    window->transport().pressPlayPause();
    EXPECT_FALSE(player(1).isPlaying()) << "the transport is the selected deck's";

    window->deckHeader(0).pressPlay();
    EXPECT_TRUE(player(0).isPlaying()) << "A's header plays A";
    EXPECT_FALSE(player(1).isPlaying());
    EXPECT_EQ(session().transport().selected(), 1) << "without selecting it";

    // A shot key (SHIFT: now) moves the selected deck's stem only.
    player(1).play();
    blocks(4);
    EXPECT_TRUE(window->keyPressedInContent(juce::KeyPress('o', juce::ModifierKeys::shiftModifier, 'O')));
    int runningB = 0, runningA = 0;
    for (int b = 0; b < blocksPerSecond / 4; ++b)
    {
        blocks(1);
        runningB += session().decks().deck(1).spatialPorts().motion().stemState(0) == motionlite::PadState::running;
        runningA += session().decks().deck(0).spatialPorts().motion().stemState(0) == motionlite::PadState::running;
    }
    EXPECT_GT(runningB, 0) << "B's stem moves";
    EXPECT_EQ(runningA, 0) << "A's does not";
}

// The channels' headphone keys on every page, though only LIVE shows them: on EDIT too the DJ listens into a deck.
TEST_F(TwoDecksFlow, F9AndF10AreTheChannelsHeadphoneKeys)
{
    auto& desk = session().decks().mixer();
    const juce::KeyPress f9(juce::KeyPress::F9Key), f10(juce::KeyPress::F10Key);
    for (const auto tab : {tabs::Tab::play, tabs::Tab::edit})
    {
        window->tabBar().select(tab);
        EXPECT_TRUE(window->keyPressedInContent(f9));
        EXPECT_TRUE(desk.channelCue(0).load());
        EXPECT_FALSE(desk.channelCue(1).load());
        EXPECT_TRUE(window->keyPressedInContent(f10));
        EXPECT_TRUE(desk.channelCue(0).load() && desk.channelCue(1).load()) << "both may be lit";
        EXPECT_TRUE(window->mixerPanel().phonesKey(0).getToggleState() && window->mixerPanel().phonesKey(1).getToggleState());
        EXPECT_TRUE(window->keyPressedInContent(f9));
        EXPECT_TRUE(window->keyPressedInContent(f10));
        EXPECT_FALSE(desk.channelCue(0).load() || desk.channelCue(1).load());
    }
    EXPECT_FALSE(window->keyPressedInContent(juce::KeyPress(juce::KeyPress::F9Key, juce::ModifierKeys::shiftModifier, 0)));
}

// CUE on a header, as on a CDJ: standing, it sets the cue at the playhead; playing, it goes back there and stands.
TEST_F(TwoDecksFlow, TheHeadersCueWorksAsOnACdj)
{
    ASSERT_TRUE(loads(0, four));
    window->quantize().setOn(false);
    player(0).setPosition(1.25);
    window->deckHeader(0).pressCue();
    EXPECT_NEAR(player(0).getCuePoint(), 1.25, 1e-3);
    player(0).play();
    blocks(blocksPerSecond / 2);
    window->deckHeader(0).pressCue();
    EXPECT_FALSE(player(0).isPlaying());
    EXPECT_NEAR(player(0).getPosition(), 1.25, 1e-3);
}

// Review Focus 6: an edit on the selected deck reaches it while it plays, without a restart; the
// other deck keeps what it plays.
TEST_F(TwoDecksFlow, AnEditReachesThePlayingDeckWithoutARestart)
{
    ASSERT_TRUE(loads(0, four));
    ASSERT_TRUE(loads(1, two));
    player(0).play();
    player(1).play();
    blocks(blocksPerSecond);
    const auto seeksA = player(0).seeks(), seeksB = player(1).seeks();
    const auto azimuthA = azimuthHeard(0, 0);
    ASSERT_EQ(session().transport().selected(), 1);
    ASSERT_TRUE(window->document()->insertEvent(setpos(0, 0.0, 120.0)).ok());
    blocks(2);
    EXPECT_NEAR(azimuthHeard(1, 0), 120.0f, 1e-3f) << "B hears the edit";
    EXPECT_EQ(azimuthHeard(0, 0), azimuthA) << "A does not";
    EXPECT_TRUE(player(1).isPlaying());
    EXPECT_EQ(player(1).seeks(), seeksB) << "no restart, no jump";
    EXPECT_EQ(player(0).seeks(), seeksA);
}

// Pictures of the PLAY page with two decks, and of the library's LOAD keys, at the mockup's size,
// when A3TUNES_TEST_PICTURES names a folder. A3TUNES_TEST_SET_A / _B (copies of two real sets) take
// the fixtures' place; then the process's peak memory with both decks loaded is printed too
// (Review Focus 2).
TEST_F(TwoDecksFlow, PicturesWhenAsked)
{
    const auto folder = juce::SystemStats::getEnvironmentVariable("A3TUNES_TEST_PICTURES", {});
    if (folder.isEmpty())
        GTEST_SKIP() << "A3TUNES_TEST_PICTURES is not set";
    const auto setA = juce::SystemStats::getEnvironmentVariable("A3TUNES_TEST_SET_A", four.getFullPathName());
    const auto setB = juce::SystemStats::getEnvironmentVariable("A3TUNES_TEST_SET_B", two.getFullPathName());
    window->setSize(1440, 900);
    const auto started = juce::Time::getMillisecondCounterHiRes();
    window->openFileInto(0, juce::File(setA));
    ASSERT_TRUE(uitest::pumpUntil([&] { return session().trackOf(0) != nullptr && !session().loading() && player(0).isReady(); }, 120000));
    window->openFileInto(1, juce::File(setB));
    ASSERT_TRUE(uitest::pumpUntil([&] { return session().trackOf(1) != nullptr && !session().loading() && player(1).isReady(); }, 120000));
    const auto loadedMs = juce::Time::getMillisecondCounterHiRes() - started;
    player(0).setPosition(30.0);
    player(0).play();
    player(1).setPosition(45.0);
    blocks(blocksPerSecond);
    player(0).pause();
    window->refreshTransport();

    const auto picture = [&](const juce::String& name) {
        auto* content = window->getContentComponent();
        const auto image = content->createComponentSnapshot(content->getLocalBounds());
        const auto out = juce::File(folder).getChildFile(name);
        out.deleteFile();
        juce::FileOutputStream stream(out);
        ASSERT_TRUE(stream.openedOk());
        EXPECT_TRUE(juce::PNGImageFormat().writeImageToStream(image, stream));
    };
    picture("two-decks-b-selected.png");
    window->selectDeck(0);
    window->refreshTransport();
    picture("two-decks-a-selected.png");
    picture("library-load-keys.png"); // the library under the decks

    // Slice 4: the desk while both decks play, its controls moved off their start.
    window->tabBar().select(tabs::Tab::play);
    auto& desk = window->mixerPanel();
    desk.slider(MixerPanel::Control::eqLow, 1).setValue(0.15, juce::sendNotificationSync);
    desk.slider(MixerPanel::Control::eqHigh, 0).setValue(0.7, juce::sendNotificationSync);
    desk.slider(MixerPanel::Control::filter, 0).setValue(0.3, juce::sendNotificationSync);
    window->stemLanes(1).pot(1).setValue(0.4, juce::sendNotificationSync); // the stem controls are in the lanes now
    window->stemLanes(0).muteKey(3).triggerClick();
    desk.slider(MixerPanel::Control::volume, 1).setValue(0.8, juce::sendNotificationSync);
    // The integration: deck A's pads A-D set around the playhead, so the events, the pads and the
    // desk stand in one picture with their cue lines in the strip's view.
    const auto padAt = player(0).getPosition();
    for (int pad = 0; pad < 4; ++pad)
    {
        player(0).setPosition(padAt - 6.0 + 4.0 * pad);
        window->hotCuePads(0).pressPad(pad);
    }
    player(0).pause();
    player(0).setPosition(padAt);
    player(0).play();
    player(1).play();
    for (int tick = 0; tick < 10; ++tick)
    {
        blocks(blocksPerSecond / 10);
        uitest::pumpFor(35);
    }
    window->refreshTransport();
    picture("mixer-playing-1440.png");
    window->setSize(1366, 768);
    blocks(blocksPerSecond / 10);
    uitest::pumpFor(35);
    picture("mixer-playing-1366.png");
    player(0).pause();
    player(1).pause();

    juce::String status;
    for (const auto& line : juce::StringArray::fromLines(juce::File("/proc/self/status").loadFileAsString()))
        if (line.startsWith("VmHWM") || line.startsWith("VmRSS"))
            status << line.removeCharacters("\t ") << " ";
    std::printf("[ memory ] two decks loaded in %.0f ms; decoded A %.0f MB, B %.0f MB; %s\n", loadedMs,
                (double)player(0).decodedBytes() / 1e6, (double)player(1).decodedBytes() / 1e6, status.toRawUTF8());
}

// Pictures of the hot cue markers (CueFlag.h, CueRoles.h) when A3TUNES_TEST_PICTURES names a folder: deck A
// holds a cue of every role on its eight pads, two pairs close together (E/F, G/H) so the crowding rule shows,
// at 1920x1080 and 1366x768, and each also at a quarter of its size (the glance test).
TEST_F(TwoDecksFlow, HotCueMarkerPicturesWhenAsked)
{
    const auto folder = juce::SystemStats::getEnvironmentVariable("A3TUNES_TEST_PICTURES", {});
    if (folder.isEmpty())
        GTEST_SKIP() << "A3TUNES_TEST_PICTURES is not set";
    tiny::Spec spec;
    spec.title = "Every Role";
    spec.seconds = 120.0;
    const std::pair<double, const char*> cues[] = {{0.5, "INTRO"}, {15.0, "PHRASE"}, {30.0, "BUILD"}, {45.0, "DROP"},
                                                   {70.0, "BREAK"}, {72.0, "DROP"},   {105.0, "OUTRO"}, {106.5, ""}};
    for (int pad = 0; pad < 8; ++pad)
    {
        a3t::Cue cue;
        cue.kind = a3t::Cue::Kind::hot;
        cue.slot = pad;
        cue.time = cues[pad].first;
        cue.name = cues[pad].second;
        spec.cues.push_back(cue);
    }
    const auto roles = tiny::write(music, "roles", spec);
    ASSERT_TRUE(loads(0, roles));
    ASSERT_TRUE(loads(1, two));
    player(0).setPosition(40.0);
    window->selectDeck(0);
    window->refreshTransport();

    const auto picture = [&](int width, int height) {
        window->setSize(width, height);
        uitest::pumpFor(100);
        auto* content = window->getContentComponent();
        const auto image = content->createComponentSnapshot(content->getLocalBounds());
        const auto save = [&](const juce::Image& picture, const juce::String& name) {
            const auto out = juce::File(folder).getChildFile(name);
            out.deleteFile();
            juce::FileOutputStream stream(out);
            ASSERT_TRUE(stream.openedOk());
            EXPECT_TRUE(juce::PNGImageFormat().writeImageToStream(picture, stream));
        };
        const auto size = juce::String(width) + "x" + juce::String(height);
        save(image, "hotcue-roles-" + size + ".png");
        save(image.rescaled(image.getWidth() / 4, image.getHeight() / 4, juce::Graphics::highResamplingQuality),
             "hotcue-roles-" + size + "-quarter.png");
    };
    picture(1920, 1080);
    picture(1366, 768);
}

// The first risk of the S3 map: Ctrl+S rewrites the .a3mkv while its deck may still be decoding it.
// The rewrite goes to a temporary file renamed over the original (a3t::rewriteMetadata), so the
// deck's decoders keep reading the file they opened. A3TUNES_TEST_SAVE_SET (a copy of a real set,
// which the test rewrites) makes the decode long enough to be sure the save lands inside it.
TEST_F(TwoDecksFlow, ASaveWhileTheDeckDecodesKeepsItsAudio)
{
    const auto given = juce::SystemStats::getEnvironmentVariable("A3TUNES_TEST_SAVE_SET", {});
    const auto file = given.isNotEmpty() ? juce::File(given) : four;
    window->openFileInto(0, file);
    ASSERT_TRUE(uitest::pumpUntil([&] { return session().trackOf(0) != nullptr && !session().loading(); }, 120000));
    const bool decodingAtSave = !player(0).isReady();
    ASSERT_TRUE(window->document()->insertEvent(setpos(0, 0.0, 60.0)).ok());
    ASSERT_TRUE(window->saveEdits()) << window->status();
    ASSERT_TRUE(uitest::pumpUntil([&] { return player(0).isReady(); }, 120000));
    std::printf("[ save ] the save came %s the deck had decoded the set\n", decodingAtSave ? "before" : "after");
    player(0).setPosition(1.0);
    player(0).play();
    juce::AudioBuffer<float> buffer(2, blockSize);
    float peak = 0.0f;
    for (int b = 0; b < blocksPerSecond; ++b)
    {
        session().decks().getNextAudioBlock(juce::AudioSourceChannelInfo(buffer));
        peak = std::max(peak, buffer.getMagnitude(0, blockSize));
    }
    EXPECT_GT(peak, 0.01f) << "the deck plays what it decoded";
    EXPECT_TRUE(loadTrack(file).track != nullptr) << "and the file opens, with the saved event";
}

// ---- Slice 5: the PLAY page as a dual view ------------------------------------------------------

namespace
{
const juce::Point<int> laptopSizes[] = {{1366, 768}, {1440, 900}, {1920, 1080}};
} // namespace

// PLAY: deck A left, deck B right, a sphere each in the middle (A's left of B's) with the desk under
// them; the editor's strip, panel and sphere are the EDIT tab's.
TEST_F(TwoDecksFlow, ThePlayPageIsTheDualView)
{
    ASSERT_TRUE(loads(0, four));
    ASSERT_TRUE(loads(1, two));
    for (const auto size : laptopSizes)
    {
        window->setSize(size.x, size.y);
        window->tabBar().select(tabs::Tab::edit);
        window->tabBar().select(tabs::Tab::play);
        const auto where = juce::String(size.x) + "x" + juce::String(size.y);
        const auto page = window->getContentComponent()->getLocalBounds();

        const auto gap = window->tabBar().getY(); // the window's
        EXPECT_FALSE(window->strip().isVisible()) << "the EDIT tab's strip, " << where;
        EXPECT_FALSE(window->eventPanel().isVisible()) << where;
        EXPECT_FALSE(window->viewer(SphereView::View::top).isVisible()) << "the editor's sphere is EDIT's, " << where;
        std::vector<juce::Component*> shown{&window->deckHeader(0), &window->deckHeader(1), &window->hotCuePads(0),
                                            &window->hotCuePads(1), &window->dualStrip(0), &window->dualStrip(1),
                                            &window->deckOverview(0), &window->deckOverview(1), &window->deckSphere(0),
                                            &window->deckSphere(1), &window->sphereBlobs(0), &window->sphereBlobs(1),
                                            &window->mixerPanel()};
        const auto overlay = [&](juce::Component* c) { return c == &window->sphereBlobs(0) || c == &window->sphereBlobs(1); };
        for (auto* c : shown)
        {
            EXPECT_TRUE(c->isVisible()) << where;
            EXPECT_FALSE(c->getBounds().isEmpty()) << where;
            EXPECT_TRUE(page.contains(c->getBounds())) << where;
        }
        for (auto* a : shown)
            for (auto* b : shown)
                if (a != b && !overlay(a) && !overlay(b))
                    EXPECT_FALSE(a->getBounds().intersects(b->getBounds())) << a->getName() << "/" << b->getName() << " " << where;
        for (int d = 0; d < DeckEngine::decks; ++d)
        {
            EXPECT_EQ(window->sphereBlobs(d).getBounds(), window->deckSphere(d).getBounds()) << "the overlay sits on its sphere";
            EXPECT_EQ(window->deckSphere(d).getWidth(), window->deckSphere(d).getHeight()) << "square, " << where;
        }

        const auto sphere = window->deckSphere(0).getBounds().getUnion(window->deckSphere(1).getBounds());
        EXPECT_LE(window->deckSphere(0).getRight(), window->deckSphere(1).getX()) << "A's left of B's, " << where;
        EXPECT_NEAR(sphere.getCentreX(), page.getCentreX(), 2) << "centred, " << where;
        EXPECT_LE(window->dualStrip(0).getRight(), sphere.getX()) << "A is left of the spheres, " << where;
        EXPECT_GE(window->dualStrip(1).getX(), sphere.getRight()) << "B is right of them, " << where;
        EXPECT_GE(window->mixerPanel().getY(), sphere.getBottom()) << "the desk under the spheres, " << where;
        EXPECT_NEAR(window->mixerPanel().getBounds().getCentreX(), sphere.getCentreX(), 2);
        EXPECT_LE(window->deckHeader(0).getBottom(), sphere.getY()) << "the title runs across the deck, over its sphere";
        EXPECT_GE(window->deckHeader(0).getRight(), window->deckSphere(0).getRight()) << where;
        EXPECT_LE(window->deckHeader(1).getX(), window->deckSphere(1).getX()) << where;
        for (int d = 0; d < DeckEngine::decks; ++d)
        {
            EXPECT_EQ(window->deckSphere(d).getY(), window->dualStrip(d).getY()) << "level with the lanes, " << where;
            EXPECT_EQ(window->deckSphere(d).getWidth(), window->deckSphere(d).getHeight()) << "a square, " << where;
            EXPECT_LE(window->deckSphere(d).getBottom(), window->dualStrip(d).getBottom()) << where;
        }
        // The column top to bottom (mockup play-mirrored): title, lanes, overview, tempo, hot cues, 3D keys.
        EXPECT_LE(window->deckHeader(0).getBottom(), window->dualStrip(0).getY());
        EXPECT_LE(window->dualStrip(0).getBottom(), window->deckOverview(0).getY());
        EXPECT_LE(window->deckOverview(0).getBottom(), window->tempoRow(0).getY());
        EXPECT_GE(window->hotCuePads(0).getY(), window->deckOverview(0).getBottom()) << "the tiles stand in a row under it";
        EXPECT_GE(window->shotKeys(0).getY(), window->deckOverview(0).getBottom());
        EXPECT_TRUE(window->hotCuePads(0).getBounds().getHorizontalRange().getIntersectionWith(
                        window->shotKeys(0).getBounds().getHorizontalRange()).isEmpty()) << "side by side, " << where;
        EXPECT_GE(window->dualStrip(0).getHeight(), 4 * 20) << "a strip stays readable, " << where;
        EXPECT_GE(window->mixerPanel().getHeight(), page.getHeight() / 5) << where;
        for (int deck = 0; deck < DeckEngine::decks; ++deck)
        {
            const auto& pads = window->hotCuePads(deck);
            for (int pad = 0; pad < HotCues::pads; ++pad)
            {
                EXPECT_GE(pads.padArea(pad).getWidth(), 20) << "pad " << pad << " " << where;
                EXPECT_GE(pads.padArea(pad).getHeight(), 20) << "pad " << pad << " " << where;
            }
            EXPECT_EQ(window->shotKeys(deck).getBottom() - pads.getBottom(), window->tempoRow(deck).playKey().getHeight() + 3 * gap)
                << "BEAT JUMP's place, " << where;
        }

        const auto& desk = window->mixerPanel();
        for (auto* a : desk.getChildren())
        {
            if (!a->isVisible())
                continue;
            EXPECT_FALSE(a->getBounds().isEmpty()) << a->getName() << " " << where;
            EXPECT_TRUE(desk.getLocalBounds().contains(a->getBounds())) << a->getName() << " " << where;
            for (auto* b : desk.getChildren())
                if (a != b && b->isVisible())
                    EXPECT_FALSE(a->getBounds().intersects(b->getBounds())) << a->getName() << "/" << b->getName() << " " << where;
        }
    }
}

// Every part's tile is painted, the polar view's too: a corner of the ground, where no component stands, is the raised
// tile's and not the frame's.
TEST_F(TwoDecksFlow, TheWindowPaintsARaisedTileUnderEveryPart)
{
    window->tabBar().select(tabs::Tab::play);
    window->setSize(1440, 900);
    auto* content = window->getContentComponent();
    const auto image = content->createComponentSnapshot(content->getLocalBounds());
    const auto gap = window->tabBar().getY();
    for (int d = 0; d < DeckEngine::decks; ++d)
    {
        const std::vector<juce::Rectangle<int>> inTiles{window->deckSphere(d).getBounds(), window->dualStrip(d).getBounds(),
                                                        window->deckOverview(d).getBounds()};
        for (const auto& part : inTiles)
        {
            const auto under = image.getPixelAt(part.getCentreX(), part.getBottom() + gap / 2);
            EXPECT_LT(std::abs(under.getBrightness() - palette::panelBottom.getBrightness()), 0.012f)
                << under.toString() << " under " << part.toString();
            const auto over = image.getPixelAt(part.getCentreX(), part.getY() - gap / 2);
            EXPECT_GT(over.getBrightness(), under.getBrightness() + 0.01f) << "lit from above, " << part.toString();
        }
    }
}

// The stems' pot, M and S stand at the left of each deck's lanes, a row beside each stem's lane, and act on
// that deck's stems; in BROWSE (no lanes) they are not shown.
TEST_F(TwoDecksFlow, TheStemControlsStandInEachDecksLanes)
{
    ASSERT_TRUE(loads(0, four));
    ASSERT_TRUE(loads(1, two));
    window->tabBar().select(tabs::Tab::play);
    for (const auto size : laptopSizes)
    {
        window->setSize(size.x, size.y);
        window->refreshTransport();
        const auto where = juce::String(size.x) + "x" + juce::String(size.y);
        for (int d = 0; d < DeckEngine::decks; ++d)
        {
            auto& lanes = window->stemLanes(d);
            const auto& strip = window->dualStrip(d);
            ASSERT_TRUE(lanes.isVisible()) << where;
            if (d == 0)
                EXPECT_EQ(lanes.getX(), strip.getRight()) << "on the inner side of the lanes, " << where;
            else
                EXPECT_EQ(lanes.getRight(), strip.getX()) << "on the inner side of the lanes, " << where;
            EXPECT_EQ(lanes.getY(), strip.getY()) << where;
            for (int s = 0; s < strip.rowCount(); ++s)
            {
                const auto lane = strip.rowArea(s).translated(0, strip.getY()).withX(lanes.getX()).withWidth(lanes.getWidth());
                for (auto* part : std::initializer_list<juce::Component*>{&lanes.pot(s), &lanes.muteKey(s), &lanes.soloKey(s)})
                {
                    EXPECT_TRUE(part->isVisible()) << where;
                    EXPECT_TRUE(lane.contains(part->getBounds().translated(lanes.getX(), lanes.getY())))
                        << "deck " << d << " stem " << s << " " << where;
                }
            }
            EXPECT_EQ(lanes.pot(2).isVisible(), d == 0) << "B has two stems: two rows, " << where;
        }
    }
    window->stemLanes(1).pot(0).setValue(0.25, juce::sendNotificationSync);
    EXPECT_FLOAT_EQ(session().decks().mixer().stemFader(1, 0).load(), 0.25f);
    EXPECT_FLOAT_EQ(session().decks().mixer().stemFader(0, 0).load(), 1.0f);
    window->stemLanes(0).soloKey(2).triggerClick();
    uitest::pumpFor(20);
    EXPECT_TRUE(session().decks().mixer().stemSolo(0, 2).load());
    blocks(1);
    EXPECT_TRUE(player(0).isStemMuted(0)) << "the solo reaches deck A's player";
    EXPECT_FALSE(player(0).isStemMuted(2));
    EXPECT_FALSE(player(1).isStemMuted(0)) << "deck B is not touched";
}

// The EDIT page keeps its own layout: the selected deck's stem controls at the left of its strip (they
// left the desk at the right), the other deck's hidden.
TEST_F(TwoDecksFlow, TheEditPageHasTheSelectedDecksStemControls)
{
    ASSERT_TRUE(loads(0, four));
    ASSERT_TRUE(loads(1, two));
    window->setSize(1440, 900);
    window->selectDeck(1);
    window->tabBar().select(tabs::Tab::edit);
    window->refreshTransport();
    EXPECT_TRUE(window->stemLanes(1).isVisible());
    EXPECT_FALSE(window->stemLanes(0).isVisible());
    EXPECT_EQ(window->stemLanes(1).getRight(), window->strip().getX()) << "beside the editor's strip";
    EXPECT_LE(window->stemLanes(1).getBottom(), window->viewer(SphereView::View::top).getY()) << "over the viewers";
    window->selectDeck(0);
    EXPECT_TRUE(window->stemLanes(0).isVisible());
    EXPECT_FALSE(window->stemLanes(1).isVisible());
}

// EDIT is the editor's page (feedback 2026-12-18): the viewers under the strip, the workflow row under them; no
// mixer, no panel controls.
TEST_F(TwoDecksFlow, TheEditTabIsTheEditorsPage)
{
    ASSERT_TRUE(loads(0, four));
    window->setSize(1440, 900);
    window->tabBar().select(tabs::Tab::edit);
    EXPECT_TRUE(window->strip().isVisible());
    EXPECT_FALSE(window->eventPanel().isVisible()) << "its logic only; the bars are its face";
    EXPECT_TRUE(window->eventTile().isVisible());
    EXPECT_TRUE(window->viewer(SphereView::View::top).isVisible());
    EXPECT_FALSE(window->dualStrip(0).isVisible());
    EXPECT_FALSE(window->dualStrip(1).isVisible());
    EXPECT_FALSE(window->deckOverview(0).isVisible());
    EXPECT_FALSE(window->sphereBlobs(0).isVisible());
    EXPECT_FALSE(window->deckSphere(1).isVisible());
    EXPECT_GE(window->viewer(SphereView::View::top).getY(), window->strip().getBottom()) << "the viewers under the strip";
    EXPECT_GE(window->eventTile().getY(), window->viewer(SphereView::View::top).getBottom()) << "the workflow row under them";
    EXPECT_FALSE(window->mixerPanel().isVisible()) << "no mixer on EDIT";

    window->tabBar().select(tabs::Tab::play);
    EXPECT_TRUE(window->dualStrip(0).isVisible()) << "back on PLAY the dual view returns";
    EXPECT_FALSE(window->eventPanel().isVisible());
}

TEST_F(TwoDecksFlow, EachDecksStripAndOverviewShowItsOwnTrackAndPlayhead)
{
    ASSERT_TRUE(loads(0, four));
    ASSERT_TRUE(loads(1, two));
    player(0).setPosition(3.0);
    player(1).setPosition(1.0);
    window->refreshTransport();
    EXPECT_EQ(window->dualStrip(0).rowCount(), 4);
    EXPECT_EQ(window->dualStrip(1).rowCount(), 2);
    EXPECT_NEAR(window->deckOverview(0).lengthSeconds(), 6.0, 0.05);
    EXPECT_NEAR(window->dualStrip(0).playheadSeconds(), 3.0, 0.05);
    EXPECT_NEAR(window->dualStrip(1).playheadSeconds(), 1.0, 0.05);
    EXPECT_NEAR(window->deckOverview(0).playheadSeconds(), 3.0, 0.05);
    EXPECT_NEAR(window->deckOverview(1).playheadSeconds(), 1.0, 0.05);
}

TEST_F(TwoDecksFlow, EachOverviewFramesWhatItsLanesShow)
{
    ASSERT_TRUE(loads(0, four));
    ASSERT_TRUE(loads(1, two));
    window->setSize(1440, 900);
    window->tabBar().select(tabs::Tab::play);
    window->dualStrip(0).setSpanSeconds(4.0);
    player(0).setPosition(3.0);
    window->refreshTransport();
    const auto expectFrame = [&](double from, double to) {
        const auto& overview = window->deckOverview(0);
        EXPECT_NEAR(overview.shownPartArea().getX(), overview.xForSeconds(from), 2.0f);
        EXPECT_NEAR(overview.shownPartArea().getRight(), overview.xForSeconds(to), 2.0f);
    };
    expectFrame(1.0, 5.0);
    window->dualStrip(0).scrollBy(1.0);
    window->refreshTransport();
    expectFrame(2.0, 6.0);
    EXPECT_FALSE(window->deckOverview(1).shownPartArea().isEmpty()) << "deck B has its own";
}

TEST_F(TwoDecksFlow, AnEditShowsInThatDecksStripOnly)
{
    ASSERT_TRUE(loads(0, four));
    ASSERT_TRUE(loads(1, two));
    window->selectDeck(0);
    ASSERT_TRUE(window->document()->insertEvent(setpos(0, 0.0, 120.0)).ok());
    window->eventPanel().onEdited(); // as the panel reports an edit
    EXPECT_EQ(window->dualStrip(0).shownEvents().size(), 1u);
    EXPECT_TRUE(window->dualStrip(1).shownEvents().empty());
}

// A click in the other deck's strip selects that deck and seeks it; nothing else moves.
TEST_F(TwoDecksFlow, AClickInAStripSeeksThatDeckAndSelectsIt)
{
    ASSERT_TRUE(loads(0, four));
    ASSERT_TRUE(loads(1, two));
    window->selectDeck(0);
    player(0).play();
    blocks(4);
    const auto seeksA = player(0).seeks();
    const auto playingB = player(1).isPlaying();
    window->dualStrip(1).onSeek(2.5);
    EXPECT_EQ(session().transport().selected(), 1);
    EXPECT_NEAR(player(1).getPosition(), 2.5, 0.02);
    EXPECT_EQ(player(1).isPlaying(), playingB) << "a seek is not a start";
    EXPECT_TRUE(player(0).isPlaying());
    EXPECT_EQ(player(0).seeks(), seeksA) << "A was not moved";

    window->deckOverview(0).onSeek(1.5);
    EXPECT_EQ(session().transport().selected(), 0);
    EXPECT_NEAR(player(0).getPosition(), 1.5, 0.02);
}

// Eight blobs for a deck of four stems beside a deck of four; the position of each is its deck's
// events at that deck's own playhead, as the deck plays them: a block runs after each seek, as the
// device runs them (the blobs show what the spatial engine last played).
TEST_F(TwoDecksFlow, TheSphereShowsBothDecksStemsAtTheirOwnPlayheads)
{
    tiny::Spec a;
    a.title = "A";
    a.seconds = 12.0;
    a.events = {setpos(0, 0.0, 90.0), setpos(0, 8.0, -90.0)};
    tiny::Spec b;
    b.title = "B";
    b.seconds = 12.0;
    b.events = {setpos(1, 0.0, 45.0)};
    const auto fileA = tiny::write(music, "blobs-a", a), fileB = tiny::write(music, "blobs-b", b);
    ASSERT_TRUE(loads(0, fileA));
    ASSERT_TRUE(loads(1, fileB));
    window->tabBar().select(tabs::Tab::play);
    player(0).setPosition(1.0); // 120 BPM, first beat at 0.5 s: beat 1: A's stem 0 is at 90
    player(1).setPosition(1.0);
    blocks(2);
    window->refreshTransport();
    // A sphere a deck, each with its own deck's four blobs.
    const auto& blobsA = window->sphereBlobs(0);
    const auto& blobsB = window->sphereBlobs(1);
    ASSERT_EQ(blobsA.blobCount(), 4);
    ASSERT_EQ(blobsB.blobCount(), 4);
    EXPECT_FLOAT_EQ(blobsA.blob(0).direction.azimuth, 90.0f);
    EXPECT_EQ(blobsB.blob(0).deck, 1);
    EXPECT_FLOAT_EQ(blobsB.blob(1).direction.azimuth, 45.0f) << "B's stem 1";
    EXPECT_FLOAT_EQ(blobsB.blob(0).direction.azimuth, 0.0f);

    player(0).setPosition(10.0); // past A's second event, B stays
    blocks(2);
    window->refreshTransport();
    EXPECT_FLOAT_EQ(blobsA.blob(0).direction.azimuth, -90.0f);
    EXPECT_FLOAT_EQ(blobsB.blob(1).direction.azimuth, 45.0f);
    const auto selected = session().transport().selected();
    EXPECT_EQ(window->sphereBlobs(selected).selectedBlob(), window->eventPanel().selectedStem());
}

TEST_F(TwoDecksFlow, TheSpheresOfTheDualViewDoNotRecord)
{
    ASSERT_TRUE(loads(0, four));
    window->tabBar().select(tabs::Tab::edit);
    EXPECT_TRUE(window->viewer(SphereView::View::top).recArmed()) << "armed whenever the 3D editor is shown";
    window->tabBar().select(tabs::Tab::play);
    EXPECT_FALSE(window->viewer(SphereView::View::top).isVisible()) << "the editor's sphere stays on EDIT";
    for (int d = 0; d < DeckEngine::decks; ++d)
    {
        EXPECT_FALSE(window->deckSphere(d).recArmed()) << "no stray press in the middle records a stem";
        EXPECT_EQ(window->deckSphere(d).view(), SphereView::View::top) << "seen from above, as the dual view had it";
    }
    window->tabBar().select(tabs::Tab::edit);
    EXPECT_TRUE(window->viewer(SphereView::View::top).recArmed()) << "and the EDIT tab is armed as it was left";
}

// Each deck's column has its own row of 3D event keys under its overview (PLAY, DECKS); the selected
// deck's row is the lit one (the keyboard's). SPLIT, BROWSE and EDIT have none.
TEST_F(TwoDecksFlow, EachDeckHasItsOwnRowOfEventKeysUnderItsOverview)
{
    ASSERT_TRUE(loads(0, four));
    ASSERT_TRUE(loads(1, two));
    window->tabBar().select(tabs::Tab::play);
    window->selectDeck(0);
    for (const auto size : laptopSizes)
    {
        window->setSize(size.x, size.y);
        const auto where = juce::String(size.x) + "x" + juce::String(size.y);
        for (int d = 0; d < DeckEngine::decks; ++d)
        {
            const auto& row = window->shotKeys(d);
            ASSERT_TRUE(row.isVisible()) << where;
            EXPECT_GE(row.getY(), window->deckOverview(d).getBottom()) << "under its overview, " << where;
            EXPECT_EQ(row.getY(), window->hotCuePads(d).getY()) << "a tile in the row of tiles, " << where;
            EXPECT_TRUE(window->deckHeader(d).getBounds().getHorizontalRange().contains(row.getBounds().getHorizontalRange()))
                << "within its column, " << where;
            EXPECT_GT(row.getHeight(), row.getWidth()) << "a tile: taller than wide, " << where;
            EXPECT_TRUE(window->getContentComponent()->getLocalBounds().contains(row.getBounds())) << where;
            EXPECT_EQ(row.active(), d == 0) << "the selected deck's row is lit, " << where;
        }
        EXPECT_FALSE(window->transport().isVisible()) << "no row above the decks, " << where;
    }
    window->selectDeck(1);
    EXPECT_FALSE(window->shotKeys(0).active());
    EXPECT_TRUE(window->shotKeys(1).active());
    EXPECT_EQ(&window->shotKeys(), &window->shotKeys(1)) << "the keyboard's row is the selected deck's";


    // EDIT has no row of 3D keys (mockup tunes-edit-3d): its toolbar adds events; the keyboard's keys still work.
    window->tabBar().select(tabs::Tab::edit);
    EXPECT_FALSE(window->shotKeys(1).isVisible());
    EXPECT_FALSE(window->shotKeys(0).isVisible());
}

// A deck's on-screen keys act on that deck whichever was selected, and select it; the keyboard acts on
// the selected deck.
TEST_F(TwoDecksFlow, AnEventKeyActsOnItsOwnDeckAndSelectsIt)
{
    ASSERT_TRUE(loads(0, four));
    ASSERT_TRUE(loads(1, four));
    window->tabBar().select(tabs::Tab::play);
    window->selectDeck(0);
    const auto padOf = [&](int deck, motionlite::Shape shape) {
        return session().decks().deck(deck).spatialPorts().motion().padState(0, shape);
    };
    player(0).play();
    player(1).play();
    blocks(2);
    window->shotKeys(1).pad(motionlite::Shape::orbit).triggerClick();
    ASSERT_TRUE(uitest::pumpUntil([&] { return session().transport().selected() == 1; }, 2000)) << "the press selects B";
    blocks(2); // the audio thread takes the press
    EXPECT_NE(padOf(1, motionlite::Shape::orbit), motionlite::PadState::idle) << "B's ORBIT took the press";
    EXPECT_EQ(padOf(0, motionlite::Shape::orbit), motionlite::PadState::idle) << "A's did not";

    window->selectDeck(0);
    EXPECT_TRUE(window->keyPressedInContent(juce::KeyPress('c', juce::ModifierKeys(), 'c')));
    blocks(2);
    EXPECT_NE(padOf(0, motionlite::Shape::ping), motionlite::PadState::idle) << "the keyboard: the selected deck, A";
    EXPECT_EQ(padOf(1, motionlite::Shape::ping), motionlite::PadState::idle);
}

// The editor's stem is each deck's own: choosing a stem on B leaves A's as it was, and each deck's lanes
// mark its own.
TEST_F(TwoDecksFlow, EachDeckKeepsItsOwnEditorStem)
{
    ASSERT_TRUE(loads(0, four));
    ASSERT_TRUE(loads(1, four));
    window->tabBar().select(tabs::Tab::play);
    window->selectDeck(0);
    window->eventPanel().chooseStem(2);
    window->selectDeck(1);
    EXPECT_EQ(window->eventPanel().selectedStem(), 0) << "B's own, untouched";
    window->eventPanel().chooseStem(3);
    window->refreshTransport();
    EXPECT_EQ(window->dualStrip(0).selectedStem(), 2);
    EXPECT_EQ(window->dualStrip(1).selectedStem(), 3);
    window->selectDeck(0);
    EXPECT_EQ(window->eventPanel().selectedStem(), 2) << "A's back";
}

// Pictures of the dual view at the laptop's sizes (and the EDIT tab for comparison) when
// A3TUNES_TEST_PICTURES names a folder; A3TUNES_TEST_SET_A / _B take copies of two real sets.
TEST_F(TwoDecksFlow, DualViewPicturesWhenAsked)
{
    const auto folder = juce::SystemStats::getEnvironmentVariable("A3TUNES_TEST_PICTURES", {});
    if (folder.isEmpty())
        GTEST_SKIP() << "A3TUNES_TEST_PICTURES is not set";
    const auto setA = juce::SystemStats::getEnvironmentVariable("A3TUNES_TEST_SET_A", four.getFullPathName());
    const auto setB = juce::SystemStats::getEnvironmentVariable("A3TUNES_TEST_SET_B", two.getFullPathName());
    window->setSize(1440, 900);
    window->openFileInto(0, juce::File(setA));
    ASSERT_TRUE(uitest::pumpUntil([&] { return session().trackOf(0) != nullptr && !session().loading() && player(0).isReady(); }, 120000));
    window->openFileInto(1, juce::File(setB));
    ASSERT_TRUE(uitest::pumpUntil([&] { return session().trackOf(1) != nullptr && !session().loading() && player(1).isReady(); }, 120000));
    // The two decks' stems spread over the sphere, so the picture shows eight blobs and not one.
    const double azimuths[2][4] = {{50.0, 130.0, -50.0, -130.0}, {20.0, 160.0, -20.0, -160.0}};
    const double elevations[2][4] = {{10.0, 30.0, 10.0, 30.0}, {50.0, 10.0, 50.0, 10.0}};
    for (int deck = 0; deck < DeckEngine::decks; ++deck)
    {
        window->selectDeck(deck);
        for (int stem = 0; stem < 4; ++stem)
        {
            auto e = setpos(stem, 0.0, azimuths[deck][stem]);
            e.elevation = elevations[deck][stem];
            ASSERT_TRUE(window->document()->insertEvent(e).ok());
        }
    }
    // Shorter runs around the playhead, as a set's own events are: the picture then shows blocks of
    // different lengths and kinds, not only the one pos run to the track's end.
    const auto shotAt = [](int stem, double beat, a3t::Shape shape, double bars, bool reversed) {
        a3t::Event e;
        e.stem = stem;
        e.beat = beat;
        e.shape = shape;
        e.bars = bars;
        e.reversed = reversed;
        return e;
    };
    const double bpm[2] = {128.0, 130.0}, now[2] = {60.0, 75.0};
    for (int deck = 0; deck < DeckEngine::decks; ++deck)
    {
        window->selectDeck(deck);
        const auto beat = [&](double secondsFromNow) { return (now[deck] + secondsFromNow) * bpm[deck] / 60.0; };
        for (const auto& e : {shotAt(0, beat(-12.0), a3t::Shape::orbit, 4.0, false), shotAt(0, beat(2.0), a3t::Shape::orbit, 8.0, true),
                              shotAt(1, beat(-4.0), a3t::Shape::rise, 8.0, false), shotAt(1, beat(14.0), a3t::Shape::scat, 2.0, false),
                              shotAt(2, beat(5.0), a3t::Shape::ping, 4.0, false), shotAt(3, beat(-8.0), a3t::Shape::orbit, 8.0, false)})
        {
            const auto edit = window->document()->insertEvent(e);
            ASSERT_TRUE(edit.ok()) << edit.error;
        }
        auto resetAt = setpos(2, beat(-20.0), 90.0);
        ASSERT_TRUE(window->document()->insertEvent(resetAt).ok());
        resetAt.type = a3t::EventType::resetpos;
        resetAt.beat = beat(10.0);
        ASSERT_TRUE(window->document()->insertEvent(resetAt).ok());
    }
    window->selectDeck(0);
    player(0).setPosition(60.0);
    player(1).setPosition(75.0);
    for (int pad = 0; pad < 3; ++pad)
    {
        player(0).setPosition(56.0 + 4.0 * pad);
        window->hotCuePads(0).pressPad(pad);
    }
    player(1).setPosition(70.0);
    window->hotCuePads(1).pressPad(0);
    player(0).pause();
    player(0).setPosition(60.0);
    player(1).pause();
    player(1).setPosition(75.0);
    player(0).play();
    player(1).play();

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
    for (const auto size : laptopSizes)
    {
        window->setSize(size.x, size.y);
        for (int tick = 0; tick < 10; ++tick)
        {
            blocks(blocksPerSecond / 10);
            uitest::pumpFor(35);
        }
        window->refreshTransport();
        picture("dual-view-" + juce::String(size.x) + "x" + juce::String(size.y) + ".png");
    }
    window->tabBar().select(tabs::Tab::edit);
    window->setSize(1440, 900);
    window->refreshTransport();
    picture("edit-tab-1440x900.png");
    player(0).pause();
    player(1).pause();
}

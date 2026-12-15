// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "EventPanel.h"
#include "ui/EditorSession.h"
#include "ui/GearKey.h"
#include "ui/MainWindow.h"
#include "ui/ShiftKey.h"
#include "ui/DeckHeader.h"
#include "ui/StemLanes.h"
#include "ui/ViewKeys.h"
#include "ui/ShotSettings.h"
#include "ui/EditToolbar.h"
#include "ui/QuantizeKeys.h"
#include "ui/Quantize.h"
#include "ui/DeckEngine.h"
#include "ui/HotCuePads.h"
#include "ui/MixerPanel.h"
#include "ui/OutputLevels.h"
#include "ui/LibraryList.h"
#include "ui/TabBar.h"
#include "ui/TransportBar.h"
#include "SphereView.h"
#include "ui/WaveformStrip.h"
#include "MessagePump.h"
#include "TinyA3mkv.h"
#include "UiTestImages.h"

#include <gtest/gtest.h>

namespace
{
juce::File indexIn(const tiny::TempDir& temp)
{
    return temp.dir.getChildFile("state/library.json");
}
} // namespace

TEST(MainWindow, OpensAndPaintsANonBlankFrame)
{
    tiny::TempDir temp;
    MainWindow window(temp.dir, indexIn(temp));
    auto* content = window.getContentComponent();
    ASSERT_NE(content, nullptr);
    ASSERT_FALSE(content->getLocalBounds().isEmpty());

    const auto frame = content->createComponentSnapshot(content->getLocalBounds());
    EXPECT_GT(uitest::distinctColours(frame), 1);
}

namespace
{
int tooltipWindowsOnTheDesktop()
{
    int count = 0;
    auto& desktop = juce::Desktop::getInstance();
    for (int i = 0; i < desktop.getNumComponents(); ++i)
        if (dynamic_cast<juce::TooltipWindow*>(desktop.getComponent(i)) != nullptr)
            ++count;
    return count;
}
} // namespace

// Every setTooltip in the GUI (Settings, 3D, FULL, the shot keys, the disabled Separate key) shows
// nothing unless a TooltipWindow exists. A TooltipWindow is on the desktop only while it shows a tip.
TEST(MainWindow, ShowsTheTooltipsTheControlsCarry)
{
    ASSERT_EQ(tooltipWindowsOnTheDesktop(), 0);
    {
        tiny::TempDir temp;
        MainWindow window(temp.dir, indexIn(temp));
        window.tooltipWindow().displayTip({100, 100}, "a tip");
        EXPECT_EQ(tooltipWindowsOnTheDesktop(), 1);
    }
    EXPECT_EQ(tooltipWindowsOnTheDesktop(), 0) << "the window takes its tip with it";
}

TEST(MainWindow, ClosingItDoesNotCrash)
{
    tiny::TempDir temp;
    auto window = std::make_unique<MainWindow>(temp.dir, indexIn(temp));
    bool asked = false;
    window->onCloseRequested = [&asked] { asked = true; };
    window->closeButtonPressed();
    EXPECT_TRUE(asked);
    window.reset();
}

TEST(MainWindow, ShowingATrackPutsItInTheStrip)
{
    tiny::TempDir temp;
    const auto loaded = loadTrack(tiny::write(temp.dir, "shown"));
    ASSERT_NE(loaded.track, nullptr) << loaded.error;

    MainWindow window(temp.dir, indexIn(temp));
    window.tabBar().select(tabs::Tab::edit); // the editor's page (PLAY is the dual view)
    window.showTrack(loaded.track);
    EXPECT_TRUE(window.strip().isVisible());
    EXPECT_EQ(window.strip().rowCount(), 4);
    EXPECT_FALSE(window.strip().getBounds().isEmpty());
}

TEST(MainWindow, ACorruptIndexIsKeptAndNamedInTheStatusLine)
{
    tiny::TempDir temp;
    const auto index = indexIn(temp);
    index.getParentDirectory().createDirectory();
    ASSERT_TRUE(index.replaceWithText("{ not json"));
    {
        MainWindow window(temp.dir, index);
        EXPECT_TRUE(window.status().contains("library.json")) << window.status();
    }
    EXPECT_EQ(index.loadFileAsString(), "{ not json") << "a corrupt index is not overwritten";
}

namespace
{
std::shared_ptr<const LoadedTrack> trackWith(const tiny::TempDir& temp, std::vector<a3t::Event> events, bool grid = true)
{
    tiny::Spec spec;
    spec.events = std::move(events);
    spec.grid = grid;
    const auto loaded = loadTrack(tiny::write(temp.dir, grid ? "edit" : "nogrid", spec));
    EXPECT_NE(loaded.track, nullptr) << loaded.error;
    return loaded.track;
}
} // namespace

// The EDIT page as the mockup (tunes-edit-3d, 2026-12-12) draws it: the polar view over its view bar left of the
// lanes (each stem's G, W, M, S at their left), the toolbar across the full width, the settings box with the
// HOTCUE tile at its right, the deck select bar last. The editor's panel is its logic only: hidden.
TEST(MainWindow, TheEditPageLaysOutAsTheMockup)
{
    tiny::TempDir temp;
    MainWindow window(temp.dir, indexIn(temp));
    window.tabBar().select(tabs::Tab::edit);
    for (auto size : {juce::Point<int>{1440, 900}, juce::Point<int>{1366, 768}, juce::Point<int>{1920, 1080}})
    {
        window.setSize(size.x, size.y);
        window.showTrack(trackWith(temp, {}));
        const auto strip = window.strip().getBounds(), sphere = window.sphere().getBounds(),
                   view = window.viewKeys().getBounds(), lanes = window.stemLanes(0).getBounds(),
                   bar = window.editToolbar().getBounds(), settings = window.shotSettings().getBounds(),
                   hotcue = window.hotCuePads(0).getBounds(), deckA = window.deckHeader(0).getBounds(),
                   deckB = window.deckHeader(1).getBounds();
        for (auto r : {strip, sphere, view, lanes, bar, settings, hotcue, deckA, deckB})
            ASSERT_FALSE(r.isEmpty()) << size.x << "x" << size.y;
        EXPECT_LE(sphere.getBottom(), view.getY()) << "the view bar under the polar view";
        EXPECT_LE(view.getRight(), lanes.getX());
        EXPECT_LE(lanes.getRight(), strip.getX()) << "G W M S at the lanes' left";
        EXPECT_LE(std::max(strip.getBottom(), view.getBottom()), bar.getY());
        EXPECT_LE(bar.getX(), sphere.getX()) << "the toolbar runs the full width";
        EXPECT_GE(bar.getRight(), strip.getRight());
        EXPECT_LE(bar.getBottom(), settings.getY());
        EXPECT_EQ(settings.getY(), hotcue.getY());
        EXPECT_LE(settings.getRight(), hotcue.getX()) << "HOTCUE at the settings' right";
        EXPECT_LE(settings.getBottom(), deckA.getY()) << "the deck select bar last";
        EXPECT_EQ(deckA.getY(), deckB.getY());
        EXPECT_LT(deckA.getRight(), deckB.getX());
        EXPECT_FALSE(window.eventPanel().isVisible()) << "the panel's controls are the bars now";
        EXPECT_FALSE(window.strip().nameColumn()) << "no lane-name column";
        EXPECT_TRUE(window.stemLanes(0).isVisible());
        EXPECT_FALSE(window.stemLanes(1).isVisible()) << "the selected deck's lanes only";
    }
}

// The desk is LIVE's: EDIT has no mixer (mockup tunes-edit-3d); on LIVE its controls are the decks' own desk.
TEST(MainWindow, TheMixerIsOnTheLivePageOnly)
{
    tiny::TempDir temp;
    MainWindow window(temp.dir, indexIn(temp));
    window.setSize(1440, 900);
    window.showTrack(trackWith(temp, {}));
    window.tabBar().select(tabs::Tab::edit);
    EXPECT_FALSE(window.mixerPanel().isVisible()) << "EDIT: no mixer";
    window.tabBar().select(tabs::Tab::play);
    EXPECT_TRUE(window.mixerPanel().isVisible());
    window.mixerPanel().slider(MixerPanel::Control::volume, 1).setValue(0.25, juce::sendNotificationSync);
    EXPECT_FLOAT_EQ(window.session().decks().mixer().channel(1).volume.load(), 0.25f);
}

// EDIT's HOTCUE tile (mockup tunes-edit-3d): the selected deck's pads A-H in four columns of two rows, at the
// settings box's right; the other deck's are not shown. LIVE shows both decks' tiles.
TEST(MainWindow, TheEditPageShowsTheSelectedDecksHotCueTile)
{
    tiny::TempDir temp;
    MainWindow window(temp.dir, indexIn(temp));
    window.setSize(1440, 900);
    window.showTrack(trackWith(temp, {}));
    window.tabBar().select(tabs::Tab::edit);
    auto& pads = window.hotCuePads(0);
    EXPECT_TRUE(pads.isVisible());
    EXPECT_FALSE(window.hotCuePads(1).isVisible()) << "the selected deck's only";
    EXPECT_EQ(pads.padArea(1).getY(), pads.padArea(0).getY()) << "B beside A";
    EXPECT_EQ(pads.padArea(3).getY(), pads.padArea(0).getY()) << "four in a row";
    EXPECT_GT(pads.padArea(4).getY(), pads.padArea(0).getY()) << "E under A";
    EXPECT_EQ(pads.padArea(4).getX(), pads.padArea(0).getX());
    EXPECT_TRUE(pads.deleteArea().isEmpty()) << "no DELETE key: SHIFT and a pad deletes";
    for (int pad = 0; pad < HotCues::pads; ++pad)
        EXPECT_TRUE(pads.getLocalBounds().contains(pads.padArea(pad))) << pad;
    window.selectDeck(1);
    EXPECT_TRUE(window.hotCuePads(1).isVisible());
    EXPECT_FALSE(window.hotCuePads(0).isVisible());
    window.tabBar().select(tabs::Tab::play);
    EXPECT_TRUE(window.hotCuePads(0).isVisible()) << "LIVE: both decks' tiles";
    EXPECT_TRUE(window.hotCuePads(1).isVisible());
}

// Tabs (CDJ page plan, Phase 1): BROWSE first, a shown track brings PLAY up, the library is a page
// of its own, MENU opens the Settings window and leaves the page.
TEST(MainWindow, TheTabsSwitchThePages)
{
    tiny::TempDir temp;
    MainWindow window(temp.dir, indexIn(temp));
    auto& bar = window.tabBar();
    EXPECT_EQ(bar.model().active(), tabs::Tab::play) << "PLAY: the decks over the library";
    EXPECT_TRUE(window.library().isVisible());
    EXPECT_FALSE(window.strip().isVisible());
    EXPECT_FALSE(window.eventPanel().isVisible());

    window.showTrack(trackWith(temp, {}));
    EXPECT_EQ(bar.model().active(), tabs::Tab::play);
    EXPECT_TRUE(window.library().isVisible()) << "PLAY: the library under the decks";
    EXPECT_FALSE(window.transport().isVisible()) << "the transport is EDIT's";
    for (const juce::Component* c : {(juce::Component*)&window.dualStrip(0), (juce::Component*)&window.dualStrip(1),
                                     (juce::Component*)&window.deckSphere(0), (juce::Component*)&window.hotCuePads(0)})
    {
        EXPECT_TRUE(c->isVisible());
        EXPECT_FALSE(c->getBounds().isEmpty());
    }
    EXPECT_FALSE(window.strip().isVisible()) << "PLAY is the dual view: the editor's strip and panel are EDIT's";
    EXPECT_FALSE(window.eventPanel().isVisible());

    bar.select(tabs::Tab::edit);
    EXPECT_TRUE(window.strip().isVisible()) << "EDIT > 3D is the editor's page, as it was";
    EXPECT_TRUE(window.editToolbar().isVisible()) << "its bars (mockup tunes-edit-3d)";
    EXPECT_FALSE(window.eventPanel().isVisible()) << "the panel is their logic only";
    EXPECT_FALSE(window.dualStrip(0).isVisible());
    window.showTrack(trackWith(temp, {}));
    EXPECT_EQ(bar.model().active(), tabs::Tab::edit) << "a track shown on the page stays there";

    bar.select(tabs::Tab::play);
    EXPECT_TRUE(window.library().isVisible());
    EXPECT_FALSE(window.library().getBounds().isEmpty());
    EXPECT_FALSE(window.strip().isVisible());

    EXPECT_EQ(window.settingsPanel(), nullptr);
    EXPECT_TRUE(window.gearKey().isVisible());
    EXPECT_EQ(window.gearKey().getRight(), window.outputLevels().getParentWidth() - (window.gearKey().getY()))
        << "at the key row's right end, a gap from the window's edge";
    window.gearKey().triggerClick();
    juce::MessageManager::getInstance()->runDispatchLoopUntil(50);
    EXPECT_NE(window.settingsPanel(), nullptr) << "the gear opens the Settings window";
    EXPECT_EQ(bar.model().active(), tabs::Tab::play) << "and leaves the page";
    EXPECT_TRUE(window.library().isVisible());
    EXPECT_LE(window.outputLevels().getRight(), window.gearKey().getX()) << "the pots left of the gear";
}

// A GUI test must paint: the EDIT page at the mockup's size (1920 x 1080) draws the header, the polar view and its
// bar, the lanes, the toolbar, the settings box, the HOTCUE tile and the deck select bar. With
// A3TUNES_TEST_PICTURES set, the frame is written as tunes-edit-3d.png.
TEST(MainWindow, TheEditPagePaintsAtTheMockupsSize)
{
    tiny::TempDir temp;
    MainWindow window(temp.dir, indexIn(temp));
    window.setSize(1920, 1080);
    window.tabBar().select(tabs::Tab::edit);
    window.showTrack(trackWith(temp, {tiny::shot(1, 2.0)}));
    auto& strip = window.strip();
    strip.clickAt({strip.xForSeconds(1.5), (float)strip.rowArea(1).getCentreY()});
    ASSERT_EQ(window.document()->selected(), 0);
    auto* content = window.getContentComponent();
    const auto frame = content->createComponentSnapshot(content->getLocalBounds());
    for (const juce::Component* c :
         {(juce::Component*)&window.tabBar(), (juce::Component*)&window.strip(), (juce::Component*)&window.sphere(),
          (juce::Component*)&window.viewKeys(), (juce::Component*)&window.editToolbar(),
          (juce::Component*)&window.shotSettings(), (juce::Component*)&window.hotCuePads(0),
          (juce::Component*)&window.deckHeader(0), (juce::Component*)&window.deckHeader(1)})
        EXPECT_GT(uitest::pixelsUnlike(frame, c->getBoundsInParent(), juce::Colour(0xff121315)), 500)
            << c->getBoundsInParent().toString();
    const auto settings = window.shotSettings().getBoundsInParent();
    EXPECT_GT(uitest::distinctColours(frame, settings), 4) << "a shot is selected: its shape lit";
    EXPECT_TRUE(window.editToolbar().titleText().contains("Shot")) << window.editToolbar().titleText();

    const auto folder = juce::SystemStats::getEnvironmentVariable("A3TUNES_TEST_PICTURES", {});
    if (folder.isEmpty())
        return;
    const auto out = juce::File(folder).getChildFile("tunes-edit-3d.png");
    out.deleteFile();
    juce::FileOutputStream stream(out);
    ASSERT_TRUE(stream.openedOk());
    EXPECT_TRUE(juce::PNGImageFormat().writeImageToStream(frame, stream));
}

TEST(MainWindow, SelectingAMarkerSelectsTheDocumentEvent)
{
    tiny::TempDir temp;
    MainWindow window(temp.dir, indexIn(temp));
    window.tabBar().select(tabs::Tab::edit); // the editor's page (PLAY is the dual view)
    window.showTrack(trackWith(temp, {tiny::shot(1, 2.0)})); // stem 2 at 1.5 s
    ASSERT_NE(window.document(), nullptr);
    EXPECT_FALSE(window.eventPanel().canEdit());

    auto& strip = window.strip();
    strip.clickAt({strip.xForSeconds(1.5), (float)strip.rowArea(1).getCentreY()});
    EXPECT_EQ(window.document()->selected(), 0);
    EXPECT_TRUE(window.eventPanel().canEdit());
    EXPECT_EQ(window.sphere().selectedStemShown(), 1);

    // An edit in the panel reaches the strip: the marker moves with the event.
    window.eventPanel().enterBeat("4"); // 2.5 s
    EXPECT_EQ(window.document()->events()[0].beat, 4.0);
    EXPECT_EQ(strip.selectedEvent(), 0);
    int hit = -1;
    strip.onSelectEvent = [&hit](int i) { hit = i; };
    strip.clickAt({strip.xForSeconds(2.5), (float)strip.rowArea(1).getCentreY()});
    EXPECT_EQ(hit, 0);
}

TEST(MainWindow, WithoutAGridThePanelSaysWhy)
{
    tiny::TempDir temp;
    MainWindow window(temp.dir, indexIn(temp));
    window.showTrack(trackWith(temp, {tiny::shot(0, 2.0)}, false));
    EXPECT_TRUE(window.eventPanel().reason().contains("grid")) << window.eventPanel().reason();
    EXPECT_FALSE(window.eventPanel().canAdd());
}

// Plan 11, Task 5.5: the editor works on one stem. A marker in the strip selects its stem in the
// panel, the sphere and the strip; a stem key of another stem clears that selection.
TEST(MainWindow, TunesWiringSelectsStemFromStrip)
{
    tiny::TempDir temp;
    MainWindow window(temp.dir, indexIn(temp));
    window.tabBar().select(tabs::Tab::edit); // the editor's page (PLAY is the dual view)
    window.showTrack(trackWith(temp, {tiny::shot(1, 2.0)})); // stem 2 at 1.5 s
    auto& strip = window.strip();
    auto& panel = window.eventPanel();
    EXPECT_EQ(panel.selectedStem(), 0);
    EXPECT_EQ(window.sphere().selectedStemShown(), 0) << "a stem is always shown in full";
    EXPECT_EQ(strip.selectedStem(), 0);

    strip.clickAt({strip.xForSeconds(1.5), (float)strip.rowArea(1).getCentreY()});
    ASSERT_EQ(window.document()->selected(), 0);
    EXPECT_EQ(panel.selectedStem(), 1);
    EXPECT_TRUE(panel.stemKey(1).getToggleState());
    EXPECT_EQ(window.sphere().selectedStemShown(), 1);
    EXPECT_EQ(strip.selectedStem(), 1) << "the strip highlights the stem's markers";

    panel.chooseStem(3);
    EXPECT_EQ(window.document()->selected(), -1) << "another stem's key clears the selection";
    EXPECT_EQ(strip.selectedEvent(), -1);
    EXPECT_EQ(strip.selectedStem(), 3);
    EXPECT_EQ(window.sphere().selectedStemShown(), 3);
    EXPECT_FALSE(window.document()->canUndo()) << "selecting is no edit";
}

TEST(MainWindow, RecActsOnTheSelectedStem)
{
    tiny::TempDir temp;
    MainWindow window(temp.dir, indexIn(temp));
    window.tabBar().select(tabs::Tab::edit); // the editor's page (PLAY is the dual view)
    a3t::Event pos;
    pos.type = a3t::EventType::setpos;
    pos.stem = 0;
    pos.beat = 2.0; // 1.5 s
    pos.azimuth = -20.0;
    tiny::Spec spec;
    spec.events = {pos};
    window.openFile(tiny::write(temp.dir, "rec", spec)); // opened, so the playhead has a beat
    ASSERT_TRUE(uitest::pumpUntil([&] { return window.session().track() != nullptr && !window.session().loading(); }));
    ASSERT_NE(window.document(), nullptr);
    auto& strip = window.strip();
    auto& panel = window.eventPanel();
    auto& sphere = window.sphere();

    // Stem 1's Pos set is selected; then stem 3's key. REC while standing sets a start: for stem 3.
    strip.clickAt({strip.xForSeconds(1.5), strip.blockBounds(0).getCentreY()}); // the pos block, in its lane's top row
    ASSERT_EQ(window.document()->selected(), 0);
    panel.chooseStem(2);
    ASSERT_TRUE(sphere.recArmed()) << "3D is armed whenever the 3D editor is shown";
    const auto at = sphere.pointOf(90.0, 30.0);
    sphere.dragBlob(SphereView::Blob::down, at);
    sphere.dragBlob(SphereView::Blob::up, at);

    const auto& events = window.document()->events();
    ASSERT_EQ(events.size(), 2u);
    int onStem2 = -1;
    for (int i = 0; i < (int)events.size(); ++i)
        if (events[(size_t)i].stem == 2)
            onStem2 = i;
    ASSERT_GE(onStem2, 0) << "a Pos set for the selected stem";
    EXPECT_EQ(events[(size_t)onStem2].type, a3t::EventType::setpos);
    EXPECT_NEAR(events[(size_t)onStem2].azimuth, 90.0, 1.0);
    EXPECT_NEAR(events[(size_t)onStem2].elevation, 30.0, 1.0);
    for (const auto& event : events)
        if (event.stem == 0)
            EXPECT_EQ(event.azimuth, -20.0) << "the other stem's Pos set is untouched";
    EXPECT_EQ(window.document()->selected(), onStem2);
    EXPECT_EQ(panel.selectedStem(), 2);
    EXPECT_EQ(sphere.selectedStemShown(), 2);
}

// The mockup has no stem keys: a stem's lane in the strip chooses the stem the editor works on.
TEST(MainWindow, AClickOnAStemsLaneChoosesThatStem)
{
    tiny::TempDir temp;
    MainWindow window(temp.dir, indexIn(temp));
    window.tabBar().select(tabs::Tab::edit); // the editor's page (PLAY is the dual view)
    window.setSize(1440, 900);
    window.showTrack(trackWith(temp, {tiny::shot(1, 2.0)})); // stem 2 at 1.5 s
    auto& strip = window.strip();
    auto& panel = window.eventPanel();
    strip.clickAt({strip.xForSeconds(1.5), (float)strip.rowArea(1).getCentreY()});
    ASSERT_EQ(window.document()->selected(), 0);

    strip.clickAt(strip.rowArea(3).withRight(strip.waveArea().getX()).getCentre().toFloat());
    EXPECT_EQ(panel.selectedStem(), 3);
    EXPECT_EQ(strip.selectedStem(), 3);
    EXPECT_EQ(window.sphere().selectedStemShown(), 3);
    EXPECT_EQ(window.document()->selected(), -1) << "another stem clears the selection, as its key did";
    EXPECT_FALSE(window.document()->canUndo()) << "choosing is no edit";
}

// Gone from EDIT (mockup tunes-edit-3d): the transport (play/pause, counter), LISTEN and the 3D REC key. 3D is
// armed whenever the 3D editor is shown, and only then.
TEST(MainWindow, TheEditPageHasNoTransportListenOrRecKey)
{
    tiny::TempDir temp;
    MainWindow window(temp.dir, indexIn(temp));
    window.setSize(1440, 900);
    window.showTrack(trackWith(temp, {}));
    window.tabBar().select(tabs::Tab::edit);
    EXPECT_FALSE(window.transport().isVisible());
    EXPECT_FALSE(window.transport().listenKeys().isShowing());
    EXPECT_FALSE(window.eventPanel().isShowing()) << "nor the panel's REC, SNAP, LISTEN or SELECTED";
    EXPECT_TRUE(window.eventPanel().recArmed());
    EXPECT_TRUE(window.sphere().recArmed());
    window.tabBar().select(tabs::Tab::play);
    EXPECT_FALSE(window.eventPanel().recArmed()) << "LIVE: not armed";
    window.tabBar().select(tabs::Tab::edit);
    EXPECT_TRUE(window.eventPanel().recArmed());
}

// QUANTIZE and SNAP are one switch with one step (decided 2026-12-12): the header's keys set what REC snaps to.
TEST(MainWindow, QuantizeIsTheEditorsSnap)
{
    tiny::TempDir temp;
    MainWindow window(temp.dir, indexIn(temp));
    EXPECT_EQ(window.eventPanel().snapDivision(), std::optional<double>(0.25)) << "on at 1/16 from the start";
    window.quantizeKeys().resolution().setSelectedItemIndex(0, juce::sendNotificationSync); // 1/4
    EXPECT_EQ(window.eventPanel().snapDivision(), std::optional<double>(1.0));
    window.quantizeKeys().key().onClick();
    EXPECT_FALSE(window.quantize().on());
    EXPECT_EQ(window.eventPanel().snapDivision(), std::nullopt) << "off: free";
}

// The settings box never changes its fields (decided 2026-12-12): with a shot selected it shows and edits that
// shot; with nothing selected it shows and edits the defaults for the next new shot, its captions saying (NEW).
// ADD SHOT puts the defaults into the shot it adds.
TEST(MainWindow, TheSettingsBoxEditsTheSelectedShotOrTheNextNewOne)
{
    tiny::TempDir temp;
    MainWindow window(temp.dir, indexIn(temp));
    window.tabBar().select(tabs::Tab::edit);
    window.setSize(1440, 900);
    window.openFile(tiny::write(temp.dir, "defaults", {}));
    ASSERT_TRUE(uitest::pumpUntil([&] { return window.session().track() != nullptr && !window.session().loading(); }));
    window.refreshTransport();
    auto& box = window.shotSettings();
    ASSERT_EQ(window.document()->selected(), -1);
    EXPECT_TRUE(box.shown().isNew);
    EXPECT_TRUE(box.captions()[0].contains("(NEW)")) << box.captions()[0];
    EXPECT_TRUE(box.shapeKey(a3t::Shape::orbit).getToggleState()) << "the default shape lit";
    EXPECT_TRUE(box.shapeKey(a3t::Shape::scat).isEnabled()) << "the defaults can be edited";

    box.shapeKey(a3t::Shape::scat).onClick();
    box.longerKey().onClick();
    box.reverseKey().onClick();
    EXPECT_TRUE(box.shapeKey(a3t::Shape::scat).getToggleState());
    EXPECT_EQ(box.lengthText(), "8") << "the bare number: no BAR(S)";
    EXPECT_FALSE(window.document()->canUndo()) << "a default is no edit";

    window.editToolbar().addKey(a3t::EventType::shot).onClick();
    ASSERT_EQ(window.document()->events().size(), 1u);
    const auto added = window.document()->events()[0];
    EXPECT_EQ(added.shape, a3t::Shape::scat);
    EXPECT_DOUBLE_EQ(added.bars, 8.0);
    EXPECT_TRUE(added.reversed);
    EXPECT_EQ(window.document()->selected(), 0) << "the new shot is selected";
    EXPECT_FALSE(box.shown().isNew);
    EXPECT_FALSE(box.captions()[0].contains("(NEW)"));

    box.shapeKey(a3t::Shape::rise).onClick();
    EXPECT_EQ(window.document()->events()[0].shape, a3t::Shape::rise) << "selected: a tap edits the shot";
    window.editToolbar().undoKey().onClick();
    EXPECT_EQ(window.document()->events()[0].shape, a3t::Shape::scat) << "undoable";

    window.document()->select(-1);
    window.eventPanel().refresh();
    window.refreshTransport();
    EXPECT_TRUE(box.shown().isNew);
    EXPECT_TRUE(box.shapeKey(a3t::Shape::scat).getToggleState()) << "the defaults as they were left";
}

// SPEED is set like LENGTH (2026-12-12): a readout between two keys, < x1 > faster to the right, slower to
// the left; no SPEED key.
TEST(MainWindow, SpeedIsAStepperLikeLength)
{
    tiny::TempDir temp;
    MainWindow window(temp.dir, indexIn(temp));
    window.tabBar().select(tabs::Tab::edit);
    window.setSize(1440, 900);
    window.openFile(tiny::write(temp.dir, "speed", {}));
    ASSERT_TRUE(uitest::pumpUntil([&] { return window.session().track() != nullptr && !window.session().loading(); }));
    window.refreshTransport();
    auto& box = window.shotSettings();
    EXPECT_EQ(box.speedText(), "1") << "the bare number: no x";
    box.fasterKey().onClick();
    EXPECT_EQ(box.speedText(), "2");
    box.slowerKey().onClick();
    box.slowerKey().onClick();
    EXPECT_EQ(box.speedText(), juce::String::fromUTF8("\xc2\xbd"));
    const auto speed = box.speedText().isNotEmpty() ? box.slowerKey().getBounds() : juce::Rectangle<int>();
    EXPECT_EQ(box.slowerKey().getWidth(), box.shorterKey().getWidth()) << "the keys of both steppers alike";
    EXPECT_EQ(box.slowerKey().getX(), box.shorterKey().getX());
    EXPECT_EQ(box.fasterKey().getRight(), box.longerKey().getRight());
    EXPECT_LT(speed.getY(), box.shorterKey().getY()) << "SPEED's stepper over LENGTH's";
    EXPECT_GT(box.slowerKey().getWidth() * 2, 3 * box.speedReadoutBounds().getWidth()) << "a small readout, big keys";
    EXPECT_GT(box.shorterKey().getWidth() * 2, 3 * box.lengthReadoutBounds().getWidth());
}

// The height modulation (2026-12-15): HEIGHT, DEPTH and RATE pots and the INVERT key beside the others. With a shot
// selected they edit it (one undo step each); with nothing selected they set the next new shot's defaults.
TEST(MainWindow, TheHeightPotsEditTheSelectedShotOrTheNextNewOne)
{
    tiny::TempDir temp;
    MainWindow window(temp.dir, indexIn(temp));
    window.tabBar().select(tabs::Tab::edit);
    window.setSize(1440, 900);
    window.openFile(tiny::write(temp.dir, "height", {}));
    ASSERT_TRUE(uitest::pumpUntil([&] { return window.session().track() != nullptr && !window.session().loading(); }));
    window.refreshTransport();
    auto& box = window.shotSettings();
    EXPECT_EQ(box.heightText(), "HEIGHT AUTO") << "unset: the shape's own";
    EXPECT_EQ(box.captions().size(), 4) << "a fourth section";
    EXPECT_TRUE(box.captions()[3].startsWith("HEIGHT"));

    box.heightPot().setValue(35.0, juce::sendNotificationSync);
    box.depthPot().setValue(25.0, juce::sendNotificationSync);
    box.ratePot().setValue(3.0, juce::sendNotificationSync); // the fourth step of 0.25 0.5 1 2 4
    box.invertKey().onClick();
    EXPECT_EQ(box.heightText(), "RATE 2") << "the pot touched last";
    EXPECT_TRUE(box.invertKey().getToggleState());
    EXPECT_FALSE(window.document()->canUndo()) << "defaults are no edit";

    window.editToolbar().addKey(a3t::EventType::shot).onClick();
    ASSERT_EQ(window.document()->events().size(), 1u);
    const auto added = window.document()->events()[0];
    EXPECT_EQ(added.elevBase, std::optional<double>(35.0));
    EXPECT_EQ(added.elevDepth, std::optional<double>(25.0));
    EXPECT_DOUBLE_EQ(added.elevRate, 2.0);
    EXPECT_TRUE(added.elevInvert);

    box.depthPot().setValue(40.0, juce::sendNotificationSync);
    EXPECT_EQ(window.document()->events()[0].elevDepth, std::optional<double>(40.0)) << "selected: a pot edits the shot";
    box.invertKey().onClick();
    EXPECT_FALSE(window.document()->events()[0].elevInvert);
    window.editToolbar().undoKey().onClick();
    EXPECT_TRUE(window.document()->events()[0].elevInvert) << "undoable";
    EXPECT_DOUBLE_EQ(box.depthPot().getValue(), 40.0);
}

// ADD lands on the beat while QUANTIZE is on, at the playhead while it is off.
TEST(MainWindow, AddLandsWhereQuantizeSays)
{
    tiny::TempDir temp;
    MainWindow window(temp.dir, indexIn(temp));
    window.tabBar().select(tabs::Tab::edit);
    window.openFile(tiny::write(temp.dir, "quantized", {}));
    ASSERT_TRUE(uitest::pumpUntil([&] { return window.session().track() != nullptr && !window.session().loading(); }));
    window.session().transport().seekFrames(juce::int64(44100 * 1.6)); // beat 2.2
    window.refreshTransport();
    window.editToolbar().addKey(a3t::EventType::shot).onClick();
    ASSERT_EQ(window.document()->events().size(), 1u);
    EXPECT_DOUBLE_EQ(window.document()->events()[0].beat, 2.0);
    window.quantize().setOn(false);
    window.eventPanel().chooseStem(1);
    window.editToolbar().addKey(a3t::EventType::shot).onClick();
    ASSERT_EQ(window.document()->events().size(), 2u);
    EXPECT_NEAR(window.document()->events()[(size_t)window.document()->selected()].beat, 2.2, 0.01);
}

// SHIFT and a tap on an event block deletes it (one undo step); DELETE in the toolbar deletes the selected one.
TEST(MainWindow, ShiftAndATapOnAnEventDeletesIt)
{
    tiny::TempDir temp;
    MainWindow window(temp.dir, indexIn(temp));
    window.tabBar().select(tabs::Tab::edit);
    window.showTrack(trackWith(temp, {tiny::shot(1, 2.0)})); // stem 2 at 1.5 s
    ASSERT_EQ(window.document()->events().size(), 1u);
    auto& strip = window.strip();
    const juce::Point<float> onTheBlock{strip.xForSeconds(1.5), (float)strip.rowArea(1).getCentreY()};

    window.shiftKey().state().toggle();
    strip.clickAt(onTheBlock);
    EXPECT_TRUE(window.document()->events().empty()) << "SHIFT + tap deletes";
    EXPECT_FALSE(window.shiftKey().state().latched()) << "the tap used SHIFT up";
    EXPECT_TRUE(window.status().contains("deleted")) << window.status();
    window.editToolbar().undoKey().onClick();
    ASSERT_EQ(window.document()->events().size(), 1u) << "undoable";

    strip.clickAt(onTheBlock);
    EXPECT_EQ(window.document()->selected(), 0) << "a plain tap selects";
    EXPECT_EQ(window.document()->events().size(), 1u);
    window.editToolbar().deleteKey().onClick();
    EXPECT_TRUE(window.document()->events().empty()) << "DELETE deletes the selected one";
    window.editToolbar().undoKey().onClick();
    EXPECT_EQ(window.document()->events().size(), 1u);
}

// The EDIT page shows its events as the PLAY viewer does (2026-12-12): each stem's lane filled, loops lying
// over the lanes.
TEST(MainWindow, TheEditStripShowsEventsLikeThePlayViewer)
{
    tiny::TempDir temp;
    MainWindow window(temp.dir, indexIn(temp));
    window.tabBar().select(tabs::Tab::edit);
    window.setSize(1440, 900);
    window.openFile(tiny::write(temp.dir, "lanes", {}));
    ASSERT_TRUE(uitest::pumpUntil([&] { return window.session().track() != nullptr && !window.session().loading(); }));
    window.refreshTransport();
    EXPECT_TRUE(window.strip().showsDeckLanes());
    EXPECT_EQ(window.strip().showsDeckLanes(), window.dualStrip(0).showsDeckLanes());
}

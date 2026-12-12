// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "EventPanel.h"
#include "ui/EditorSession.h"
#include "ui/GearKey.h"
#include "ui/MainWindow.h"
#include "ui/ShiftKey.h"
#include "ui/QuantizeKeys.h"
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

// The PLAY page as the mockup (tunes-play-edit3d) draws it: the sphere left of the strip, the
// editor's panel under both, as wide as the page.
TEST(MainWindow, ThePlayPageHasTheSphereLeftOfTheStripAndThePanelUnderBoth)
{
    tiny::TempDir temp;
    MainWindow window(temp.dir, indexIn(temp));
    window.tabBar().select(tabs::Tab::edit); // the editor's page (PLAY is the dual view)
    window.setSize(1440, 900);
    window.showTrack(trackWith(temp, {}));
    const auto strip = window.strip().getBounds(), panel = window.eventPanel().getBounds(),
               sphere = window.sphere().getBounds();
    ASSERT_FALSE(panel.isEmpty());
    ASSERT_FALSE(sphere.isEmpty());
    EXPECT_EQ(sphere.getY(), strip.getY());
    EXPECT_LE(sphere.getRight(), strip.getX());
    EXPECT_GE(panel.getY(), std::max(strip.getBottom(), sphere.getBottom()));
    EXPECT_LE(panel.getX(), sphere.getX());
    EXPECT_GE(panel.getRight(), strip.getRight());
    EXPECT_TRUE(window.eventPanel().tiled()) << "wide: the editor's tiles";
    EXPECT_GE(window.eventPanel().tileTitles().size(), 4);
}

// Slice 4: the desk stands at the PLAY page's right, beside the sphere, the strip and the editor,
// over none of them; its controls are the decks' own desk.
TEST(MainWindow, ThePlayPageHasTheMixerAtItsRight)
{
    tiny::TempDir temp;
    MainWindow window(temp.dir, indexIn(temp));
    window.tabBar().select(tabs::Tab::edit); // the editor's page (PLAY is the dual view)
    for (auto size : {juce::Point<int>{1440, 900}, juce::Point<int>{1366, 768}})
    {
        window.setSize(size.x, size.y);
        window.showTrack(trackWith(temp, {}));
        auto& mixer = window.mixerPanel();
        const auto desk = mixer.getBounds();
        EXPECT_TRUE(mixer.isVisible());
        ASSERT_FALSE(desk.isEmpty());
        for (const juce::Component* c : {(juce::Component*)&window.strip(), (juce::Component*)&window.eventPanel(),
                                         (juce::Component*)&window.sphere()})
        {
            EXPECT_FALSE(c->getBounds().isEmpty());
            EXPECT_FALSE(c->getBounds().intersects(desk)) << size.x << "x" << size.y;
            EXPECT_LE(c->getRight(), desk.getX());
        }
    }
    window.mixerPanel().slider(MixerPanel::Control::volume, 1).setValue(0.25, juce::sendNotificationSync);
    EXPECT_FLOAT_EQ(window.session().decks().mixer().channel(1).volume.load(), 0.25f);

    window.tabBar().select(tabs::Tab::edit);
    EXPECT_TRUE(window.mixerPanel().isVisible()) << "EDIT keeps the desk";
}

// The desk's outputs in the header row (the maintainer, 2026-12-07: no long MAIN fader): MAIN, BOOTH
// and PHONES as pots at the tab row's right end, on every page, the tabs left of them.
TEST(MainWindow, TheOutputPotsStandInTheHeaderRow)
{
    tiny::TempDir temp;
    MainWindow window(temp.dir, indexIn(temp));
    window.showTrack(trackWith(temp, {}));
    for (auto size : {juce::Point<int>{1366, 768}, juce::Point<int>{1920, 1080}})
    {
        window.setSize(size.x, size.y);
        for (auto tab : {tabs::Tab::play, tabs::Tab::edit})
        {
            window.tabBar().select(tab);
            const auto& levels = window.outputLevels();
            const auto row = window.tabBar().getBounds(), box = levels.getBounds();
            EXPECT_TRUE(levels.isVisible()) << "every page";
            EXPECT_EQ(box.getY(), row.getY());
            EXPECT_EQ(box.getHeight(), row.getHeight()) << "in the tab row, not under it";
            const auto gear = window.gearKey().getBounds();
            EXPECT_EQ(gear.getY(), row.getY());
            EXPECT_EQ(gear.getHeight(), row.getHeight());
            EXPECT_LT(box.getRight(), gear.getX()) << "at the right end, left of the gear";
            EXPECT_LE(gear.getX() - box.getRight(), gear.getY()) << "one gap (the window's) between them";
            EXPECT_LE(row.getRight(), box.getX()) << "the tabs left of it";
            const auto shift = window.shiftKey().getBounds();
            EXPECT_TRUE(window.shiftKey().isVisible()) << "the one SHIFT, on every page";
            EXPECT_EQ(shift.getY(), row.getY());
            EXPECT_EQ(shift.getHeight(), row.getHeight());
            EXPECT_GE(shift.getX(), row.getRight()) << "right of the page keys";
            EXPECT_LE(shift.getRight(), box.getX()) << "left of the pots";
            const auto quantize = window.quantizeKeys().getBounds();
            EXPECT_TRUE(window.quantizeKeys().isVisible()) << "QUANTIZE and its step, on every page";
            EXPECT_EQ(quantize.getY(), row.getY());
            EXPECT_EQ(quantize.getHeight(), row.getHeight());
            EXPECT_GT(quantize.getX(), shift.getRight()) << "right of SHIFT (mockup: SHIFT QUANTIZE 1/16)";
            EXPECT_LE(quantize.getRight(), box.getX()) << "left of the pots";
            EXPECT_GE(box.getWidth(), OutputLevels::widthFor(row.getHeight()) - 1) << size.x << "x" << size.y;
            EXPECT_GE(window.tabBar().key(tabs::Tab::play).getWidth(), row.getHeight()) << "the tabs keep their room";
        }
    }
    window.outputLevels().pot(Mixer::Output::main).setValue(0.3, juce::sendNotificationSync);
    EXPECT_FLOAT_EQ(window.session().decks().mixer().main.load(), 0.3f) << "the decks' own desk";
    EXPECT_TRUE(window.outputLevels().pot(Mixer::Output::phones).isEnabled()) << "the phones play";
    EXPECT_FALSE(window.outputLevels().pot(Mixer::Output::booth).isEnabled()) << "no Booth without its channels";
}

// Hot cues and the desk together: the pad row under the headers pushes everything below it down,
// so the desk is shorter by that row. At both window sizes the pads stand above the desk, and every
// control of the desk still lies inside it, none on top of another.
TEST(MainWindow, TheHotCuePadsAndTheMixerShareThePlayPage)
{
    tiny::TempDir temp;
    MainWindow window(temp.dir, indexIn(temp));
    window.tabBar().select(tabs::Tab::edit); // the editor's page (PLAY is the dual view)
    for (auto size : {juce::Point<int>{1440, 900}, juce::Point<int>{1366, 768}})
    {
        window.setSize(size.x, size.y);
        window.showTrack(trackWith(temp, {}));
        const auto desk = window.mixerPanel().getBounds();
        ASSERT_FALSE(desk.isEmpty()) << size.x << "x" << size.y;
        for (int deck = 0; deck < DeckEngine::decks; ++deck)
        {
            const auto pads = window.hotCuePads(deck).getBounds();
            EXPECT_TRUE(window.hotCuePads(deck).isVisible());
            ASSERT_FALSE(pads.isEmpty());
            EXPECT_LE(pads.getBottom(), desk.getY()) << "deck " << deck << " at " << size.x << "x" << size.y;
            EXPECT_LE(pads.getBottom(), window.strip().getY());
        }
        const auto& panel = window.mixerPanel();
        for (auto* a : panel.getChildren())
        {
            if (!a->isVisible())
                continue;
            EXPECT_FALSE(a->getBounds().isEmpty()) << a->getName() << " at " << size.x << "x" << size.y;
            EXPECT_TRUE(panel.getLocalBounds().contains(a->getBounds())) << a->getName();
            for (auto* b : panel.getChildren())
                if (a != b && b->isVisible())
                    EXPECT_FALSE(a->getBounds().intersects(b->getBounds())) << a->getName() << " / " << b->getName();
        }
    }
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
    EXPECT_TRUE(window.eventPanel().isVisible());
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

// A GUI test must paint: the PLAY page at the mockup's size draws the tabs, the strip, the sphere
// and the panel's tiles.
TEST(MainWindow, ThePlayPagePaintsAtTheMockupsSize)
{
    tiny::TempDir temp;
    MainWindow window(temp.dir, indexIn(temp));
    window.setSize(1440, 900);
    window.showTrack(trackWith(temp, {tiny::shot(1, 2.0)}));
    auto& strip = window.strip();
    strip.clickAt({strip.xForSeconds(1.5), (float)strip.rowArea(1).getCentreY()});
    ASSERT_EQ(window.document()->selected(), 0);
    auto* content = window.getContentComponent();
    const auto frame = content->createComponentSnapshot(content->getLocalBounds());
    for (const juce::Component* c : {(juce::Component*)&window.tabBar(), (juce::Component*)&window.strip(),
                                     (juce::Component*)&window.sphere(), (juce::Component*)&window.eventPanel()})
        EXPECT_GT(uitest::pixelsUnlike(frame, c->getBoundsInParent(), juce::Colour(0xff121315)), 500)
            << c->getBoundsInParent().toString();
    const auto panel = window.eventPanel().getBoundsInParent();
    const auto shape = window.eventPanel().tileBounds("SHAPE");
    ASSERT_FALSE(shape.isEmpty()) << "a shot is selected: its SHAPE tile";
    EXPECT_GT(uitest::distinctColours(frame, shape.translated(panel.getX(), panel.getY())), 4);

    const auto folder = juce::SystemStats::getEnvironmentVariable("A3TUNES_TEST_PICTURES", {});
    if (folder.isEmpty())
        return;
    const auto out = juce::File(folder).getChildFile("tunes-play-edit3d.png");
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
    panel.pressRec();
    ASSERT_TRUE(sphere.recArmed());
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

// LISTEN (the mockup): the transport's STEMS / ORIGINAL / 3D / mode keys sit in a tile after EDIT.
TEST(MainWindow, ThePlayPageHasTheListenTile)
{
    tiny::TempDir temp;
    MainWindow window(temp.dir, indexIn(temp));
    window.tabBar().select(tabs::Tab::edit); // the editor's page (PLAY is the dual view)
    window.setSize(1440, 900);
    window.showTrack(trackWith(temp, {}));
    auto& panel = window.eventPanel();
    auto& keys = window.transport().listenKeys();
    ASSERT_TRUE(panel.tiled());
    EXPECT_EQ(panel.tileTitles()[panel.tileTitles().size() - 1], "LISTEN");
    EXPECT_EQ(keys.getParentComponent(), &panel);
    EXPECT_TRUE(keys.isVisible());
    EXPECT_TRUE(panel.tileBounds("LISTEN").contains(keys.getBounds()));

    window.transport().pressMode(StripMode::original);
    EXPECT_EQ(window.strip().mode(), StripMode::original) << "the keys work where they sit";
    window.setSize(900, 560);
    EXPECT_TRUE(keys.isVisible());
    EXPECT_FALSE(keys.getBounds().isEmpty());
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

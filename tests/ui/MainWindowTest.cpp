// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "EventDocument.h"
#include "EventPanel.h"
#include "ui/EditorSession.h"
#include "ui/GearKey.h"
#include "ui/MainWindow.h"
#include "ui/ShiftKey.h"
#include "ui/DeckHeader.h"
#include "ui/StemLanes.h"
#include "ui/ShotSettings.h"
#include "ui/ShotKeys.h"
#include "ui/EditFlow.h"
#include "ui/EditPage.h"
#include "ui/EventTile.h"
#include "ui/NextTile.h"
#include "ui/StartTile.h"
#include "ui/LengthTile.h"
#include "ui/WidthTile.h"
#include "ui/QuantizeKeys.h"
#include "ui/Quantize.h"
#include "ui/DeckEngine.h"
#include "ui/HotCuePads.h"
#include "ui/MixerPanel.h"
#include "ui/OutputLevels.h"
#include "ui/LibraryList.h"
#include "ui/TabBar.h"
#include "ui/TrackPages.h"
#include "ui/TransportBar.h"
#include "SphereView.h"
#include "ui/WaveformStrip.h"
#include "ui/Palette.h"
#include <a3t/Reader.h>
#include "MessagePump.h"
#include "TinyA3mkv.h"
#include "UiTestImages.h"

#include <gtest/gtest.h>

#include <cmath>
#include <iostream>
#include <limits>
#include <tuple>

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
        window.tooltipWindow()->displayTip({100, 100}, "a tip");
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

namespace
{
constexpr SphereView::View allViews[] = {SphereView::View::top, SphereView::View::side, SphereView::View::tilt};
} // namespace

// The EDIT page after the feedback of 2026-12-18: the deck select bar under the header; the selected deck's lanes (each
// stem's G, W, M, S at their left) across the full width; the three viewers TOP, SIDE and 3D side by side under them,
// as large as each other, HOTCUES with LISTEN EVENT beside them; then the workflow row (1 EVENT, 2 START POSITION
// over 3 LENGTH, the shot's 4 AZIMUTH and 6 ELEVATION, 7 WIDTH, 8 NEXT), with no move bar over it (its keys are tile 1's). The
// editor's panel is its logic only: hidden.
TEST(MainWindow, TheEditPageLaysOutAsTheMockup)
{
    tiny::TempDir temp;
    MainWindow window(temp.dir, indexIn(temp));
    window.tabBar().select(tabs::Tab::edit);
    for (auto size : {juce::Point<int>{1440, 900}, juce::Point<int>{1366, 768}, juce::Point<int>{1920, 1080}})
    {
        window.setSize(size.x, size.y);
        window.showTrack(trackWith(temp, {}));
        const auto page = window.getContentComponent()->getLocalBounds();
        const auto strip = window.strip().getBounds(), lanes = window.stemLanes(0).getBounds(),
                   top = window.viewer(SphereView::View::top).getBounds(),
                   side = window.viewer(SphereView::View::side).getBounds(),
                   tilt = window.viewer(SphereView::View::tilt).getBounds(),
                   event = window.eventTile().getBounds(), start = window.startTile().getBounds(),
                   length = window.lengthTile().getBounds(), settings = window.shotSettings().getBounds(),
                   width = window.widthTile().getBounds(),
                   next = window.nextTile().getBounds(), hotcue = window.hotCuePads(0).getBounds(), listen = window.listenKey().getBounds(),
                   deckA = window.deckHeader(0).getBounds(), deckB = window.deckHeader(1).getBounds();
        const auto where = juce::String(size.x) + "x" + juce::String(size.y);
        for (auto r : {strip, lanes, top, side, tilt, event, start, length, settings, width, next, hotcue, listen, deckA, deckB})
        {
            ASSERT_FALSE(r.isEmpty()) << where;
            EXPECT_TRUE(page.contains(r)) << r.toString() << " at " << where;
        }
        EXPECT_GT(deckA.getY(), window.tabBar().getBottom()) << "the deck select bar under the header";
        EXPECT_EQ(deckA.getY(), deckB.getY());
        EXPECT_LT(deckA.getRight(), deckB.getX());
        EXPECT_LE(deckA.getBottom(), std::min(lanes.getY(), strip.getY())) << "the lanes under the deck bar";
        EXPECT_EQ(lanes.getRight(), strip.getX()) << "G W M S at the lanes' left";
        EXPECT_LE(lanes.getX(), deckA.getX()) << "the lanes run the full width";
        EXPECT_GE(strip.getRight(), deckB.getRight());
        for (auto viewer : {top, side, tilt})
        {
            EXPECT_GE(viewer.getY(), strip.getBottom()) << "the viewers under the lanes, " << where;
            EXPECT_EQ(viewer.getY(), top.getY()) << "one row";
            EXPECT_EQ(viewer.getWidth(), top.getWidth()) << "as large as each other";
            EXPECT_EQ(viewer.getHeight(), top.getHeight());
            EXPECT_LT(viewer.getBottom(), event.getY()) << "the workflow row under them";
        }
        EXPECT_LE(top.getRight(), side.getX()) << "TOP, SIDE, 3D left to right";
        EXPECT_LE(side.getRight(), tilt.getX());
        EXPECT_LE(tilt.getRight(), hotcue.getX()) << "HOTCUES beside the viewers";
        EXPECT_EQ(hotcue.getY(), top.getY());
        EXPECT_TRUE(hotcue.contains(listen)) << "LISTEN EVENT in the HOTCUES tile";
        EXPECT_LT(event.getY() - top.getBottom(), window.eventTile().newKey().getHeight())
            << "no key fits between: the move bar is gone, " << where;
        for (auto r : {start, settings, width, next})
            EXPECT_EQ(r.getY(), event.getY()) << "one row";
        EXPECT_LE(event.getRight(), start.getX());
        EXPECT_LE(start.getRight(), settings.getX());
        EXPECT_EQ(length.getX(), start.getX()) << "LENGTH under START POSITION, " << where;
        EXPECT_EQ(length.getWidth(), start.getWidth());
        EXPECT_GT(length.getY(), start.getBottom());
        EXPECT_EQ(length.getBottom(), event.getBottom()) << "the two fill the row";
        EXPECT_NEAR(length.getHeight(), start.getHeight(), 1.0) << "half high each";
        EXPECT_LE(settings.getRight(), width.getX()) << "7 WIDTH between 6 and 8, " << where;
        EXPECT_LE(width.getRight(), next.getX());
        EXPECT_EQ(width.getHeight(), event.getHeight());
        EXPECT_FALSE(window.eventPanel().isVisible()) << "the panel's controls are the bars now";
        EXPECT_FALSE(window.strip().nameColumn()) << "no lane-name column";
        EXPECT_TRUE(window.stemLanes(0).isVisible());
        EXPECT_FALSE(window.stemLanes(1).isVisible()) << "the selected deck's lanes only";
    }
}

// The three viewers are always visible together, without the sphere's own tabs; each viewer keeps its one view.
TEST(MainWindow, TheEditPageHasThreeFixedViewers)
{
    tiny::TempDir temp;
    MainWindow window(temp.dir, indexIn(temp));
    window.setSize(1440, 900);
    window.tabBar().select(tabs::Tab::edit);
    window.showTrack(trackWith(temp, {}));
    for (const auto view : allViews)
    {
        auto& viewer = window.viewer(view);
        EXPECT_TRUE(viewer.isVisible());
        EXPECT_EQ(viewer.view(), view);
        for (auto* child : viewer.getChildren())
            EXPECT_FALSE(child->isVisible()) << "no view tabs in the viewer";
    }
}

// Every viewer shows all four stems at the playhead in full (2026-12-18), whichever stem the editor works on.
TEST(MainWindow, EveryViewerShowsAllStemsInFull)
{
    tiny::TempDir temp;
    MainWindow window(temp.dir, indexIn(temp));
    window.setSize(1440, 900);
    window.tabBar().select(tabs::Tab::edit);
    window.showTrack(trackWith(temp, {tiny::shot(1, 2.0)})); // stem 2 at 1.5 s
    auto& strip = window.strip();
    strip.clickAt({strip.xForSeconds(1.5), (float)strip.rowArea(1).getCentreY()});
    ASSERT_EQ(window.document()->selected(), 0);
    ASSERT_EQ(window.eventPanel().selectedStem(), 1);
    for (const auto view : allViews)
        EXPECT_EQ(window.viewer(view).selectedStemShown(), -1) << "no stem drawn pale";
    window.eventPanel().chooseStem(3);
    for (const auto view : allViews)
        EXPECT_EQ(window.viewer(view).selectedStemShown(), -1);
}

// "For all blobs the width must always be visible" (2026-12-18): every viewer draws every stem's L and
// R, not only a selected stem's from above. The deck spheres on PLAY keep their own look.
TEST(MainWindow, EveryEditViewerShowsEveryStemsWidth)
{
    tiny::TempDir temp;
    MainWindow window(temp.dir, indexIn(temp));
    for (const auto view : {SphereView::View::top, SphereView::View::side, SphereView::View::tilt})
        EXPECT_TRUE(window.viewer(view).allWidthsShown()) << "viewer " << (int)view;
    for (int deck = 0; deck < 2; ++deck)
        EXPECT_FALSE(window.deckSphere(deck).allWidthsShown()) << "deck " << deck;
}

// TOP sets the azimuth on a drag, SIDE the elevation; 3D only shows (2026-12-18).
TEST(MainWindow, TopDragsTheAzimuthSideTheElevationAndTheTiltOnlyShows)
{
    tiny::TempDir temp;
    MainWindow window(temp.dir, indexIn(temp));
    window.setSize(1440, 900);
    window.tabBar().select(tabs::Tab::edit);
    window.openFile(tiny::write(temp.dir, "rec", {})); // opened, so the playhead has a beat
    ASSERT_TRUE(uitest::pumpUntil([&] { return window.session().track() != nullptr && !window.session().loading(); }));
    ASSERT_NE(window.document(), nullptr);
    auto& top = window.viewer(SphereView::View::top);
    auto& side = window.viewer(SphereView::View::side);
    EXPECT_TRUE(top.recArmed());
    EXPECT_TRUE(side.recArmed());
    EXPECT_FALSE(window.viewer(SphereView::View::tilt).recArmed()) << "3D: display only";

    const auto drag = [](SphereView& viewer, juce::Point<float> at) {
        viewer.dragBlob(SphereView::Blob::down, at);
        viewer.dragBlob(SphereView::Blob::up, at);
    };
    drag(top, top.pointOf(90.0, 30.0));
    ASSERT_EQ(window.document()->events().size(), 1u);
    const auto& events = window.document()->events();
    EXPECT_NEAR(events[0].azimuth, 90.0, 1.0);
    EXPECT_NEAR(events[0].elevation, 0.0, 1.0) << "TOP leaves the elevation";

    drag(side, side.pointOf(0.0, 45.0));
    ASSERT_EQ(window.document()->events().size(), 1u) << "the same beat: the same position, now higher";
    EXPECT_NEAR(events[0].azimuth, 90.0, 1.0) << "SIDE leaves the azimuth";
    EXPECT_NEAR(events[0].elevation, 45.0, 1.0);

    drag(side, side.pointOf(0.0, -30.0));
    EXPECT_NEAR(events[0].elevation, -30.0, 1.0) << "below the horizon";
    EXPECT_GT(side.pointOf(90.0, -30.0).y, side.sphereArea().getCentreY()) << "SIDE draws it under the middle";
}

// The deck select bar is under the header on every EDIT page, and a track page starts under it.
TEST(MainWindow, TheDeckSelectBarIsUnderTheHeaderOnEveryEditPage)
{
    tiny::TempDir temp;
    MainWindow window(temp.dir, indexIn(temp));
    window.setSize(1440, 900);
    window.showTrack(trackWith(temp, {}));
    window.tabBar().select(tabs::Tab::edit);
    for (const auto sub : {tabs::Sub::threeD, tabs::Sub::grid, tabs::Sub::cue, tabs::Sub::stem, tabs::Sub::tags})
    {
        window.tabBar().select(sub);
        const auto where = juce::String((int)sub);
        for (int d = 0; d < DeckEngine::decks; ++d)
        {
            const auto header = window.deckHeader(d).getBounds();
            EXPECT_TRUE(window.deckHeader(d).isVisible()) << where;
            EXPECT_GT(header.getY(), window.tabBar().getBottom()) << where;
            EXPECT_LT(header.getY(), window.tabBar().getBottom() + 2 * window.tabBar().getHeight())
                << "right under the header, " << where;
        }
        if (sub == tabs::Sub::threeD)
            continue;
        EXPECT_TRUE(window.trackPages().isVisible()) << where;
        EXPECT_GE(window.trackPages().getY(), window.deckHeader(0).getBottom()) << "the page under the bar, " << where;
        EXPECT_GT(window.trackPages().getHeight(), window.getContentComponent()->getHeight() / 2) << where;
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

// EDIT's HOTCUES tile (mockup tunes-edit-workflow): the selected deck's pads A-H in two columns of four rows, the
// workflow row's last tile; the other deck's are not shown. LIVE shows both decks' tiles.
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
    EXPECT_GT(pads.padArea(2).getY(), pads.padArea(0).getY()) << "C under A: two in a row";
    EXPECT_EQ(pads.padArea(6).getX(), pads.padArea(0).getX()) << "G in A's column";
    EXPECT_LT(pads.padArea(7).getBottom(), window.listenKey().getBoundsInParent().getY() - pads.getY()) << "LISTEN under them";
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
    EXPECT_TRUE(window.eventTile().isVisible()) << "its bars (mockup tunes-edit-3d)";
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

// A GUI test must paint: the EDIT page at the mockup's size (1920 x 1080) and at the smallest screen (1366 x 768)
// draws the header, the toolbar, the three viewers, the lanes, every tile of the workflow row and LISTEN EVENT, and
// the deck select bar. With A3TUNES_TEST_PICTURES set, the frames are written as tunes-edit-3d.png (1920 x 1080) and
// tunes-edit-3d-1366x768.png.
TEST(MainWindow, TheEditPagePaintsAtTheMockupsSize)
{
    for (const auto size : {juce::Point<int>{1920, 1080}, juce::Point<int>{1366, 768}})
    {
        SCOPED_TRACE(size.toString());
        tiny::TempDir temp;
        MainWindow window(temp.dir, indexIn(temp));
        window.setSize(size.x, size.y);
        window.tabBar().select(tabs::Tab::edit);
        window.showTrack(trackWith(temp, {tiny::shot(1, 2.0)}));
        auto& strip = window.strip();
        strip.clickAt({strip.xForSeconds(1.5), (float)strip.rowArea(1).getCentreY()});
        ASSERT_EQ(window.document()->selected(), 0);
        auto* content = window.getContentComponent();
        const auto frame = content->createComponentSnapshot(content->getLocalBounds());
        for (const juce::Component* c :
             {(juce::Component*)&window.tabBar(), (juce::Component*)&window.strip(),
              (juce::Component*)&window.viewer(SphereView::View::top),
              (juce::Component*)&window.viewer(SphereView::View::side),
              (juce::Component*)&window.viewer(SphereView::View::tilt),
              (juce::Component*)&window.eventTile(), (juce::Component*)&window.startTile(),
              (juce::Component*)&window.lengthTile(), (juce::Component*)&window.shotSettings(), (juce::Component*)&window.widthTile(),
              (juce::Component*)&window.nextTile(), (juce::Component*)&window.hotCuePads(0), (juce::Component*)&window.listenKey(),
              (juce::Component*)&window.deckHeader(0), (juce::Component*)&window.deckHeader(1)})
            EXPECT_GT(uitest::pixelsUnlike(frame, c->getBoundsInParent(), juce::Colour(0xff121315)), 500)
                << c->getBoundsInParent().toString();
        const auto settings = window.shotSettings().getBoundsInParent();
        EXPECT_GT(uitest::distinctColours(frame, settings), 4) << "a shot is selected: its shape lit";
        EXPECT_EQ(window.nextTile().countText(), "event 1 of 1");
        EXPECT_TRUE(window.eventTile().statusText().contains("Shot")) << window.eventTile().statusText();

        const auto folder = juce::SystemStats::getEnvironmentVariable("A3TUNES_TEST_PICTURES", {});
        if (folder.isEmpty())
            continue;
        const auto name = size.x == 1920 ? juce::String("tunes-edit-3d.png")
                                         : "tunes-edit-3d-" + juce::String(size.x) + "x" + juce::String(size.y) + ".png";
        const auto out = juce::File(folder).getChildFile(name);
        out.deleteFile();
        juce::FileOutputStream stream(out);
        ASSERT_TRUE(stream.openedOk());
        EXPECT_TRUE(juce::PNGImageFormat().writeImageToStream(frame, stream));
    }
}

namespace
{
// The EDIT page at `size` with a shot selected, as the screenshots above have it.
void openEditPage(MainWindow& window, const tiny::TempDir& temp, juce::Point<int> size)
{
    window.setSize(size.x, size.y);
    window.tabBar().select(tabs::Tab::edit);
    window.showTrack(trackWith(temp, {tiny::shot(1, 2.0)}));
    auto& strip = window.strip();
    strip.clickAt({strip.xForSeconds(1.5), (float)strip.rowArea(1).getCentreY()});
}

// Every visible component's bounds under `parent`, depth first, and each key's letter size: one string that changes
// when any part moves or any key's letters change.
void collectBounds(juce::Component& parent, juce::String& out)
{
    for (auto* child : parent.getChildren())
    {
        if (!child->isVisible())
            continue;
        out << child->getBounds().toString() << ";";
        if (auto* key = dynamic_cast<juce::TextButton*>(child))
            out << "letters " << key->getLookAndFeel().getTextButtonFont(*key, key->getHeight()).getHeight() << ";";
        collectBounds(*child, out);
    }
}

juce::String editPageParts(MainWindow& window)
{
    std::vector<juce::Component*> parts{&window.deckHeader(0), &window.deckHeader(1), &window.stemLanes(0),
                                        &window.strip(), &window.viewer(SphereView::View::top),
                                        &window.viewer(SphereView::View::side), &window.viewer(SphereView::View::tilt),
                                        &window.hotCuePads(0), &window.listenKey(), &window.eventTile(),
                                        &window.startTile(), &window.lengthTile(), &window.widthTile(),
                                        &window.nextTile()};
    juce::String out;
    for (const auto* c : parts)
        out << c->getBoundsInParent().toString() << ";";
    return out;
}
} // namespace

// At 1920x1080 the EDIT page stays as it was before small displays got their own share (2026-12-18): every part's
// bounds, and every visible component's under the window, pinned. Tile 1's keys since INVERTED: + NEW DELETE, DUPLICATE
// INVERTED (the tile's bounds unchanged); since the thumbs-up its first row is + NEW GOOD DELETE (re-pinned: only that row's
// keys moved, the parts' bounds above are as they were).
// 2026-12-23: each deck bar ends in its < and > keys (previous / next track), the header keeps what they leave.
// Since the one grid (D6) the window's key row is as high as LIVE's keys, 38 px instead of 35: the lanes and the views give 3.
TEST(MainWindow, TheEditPageAt1920x1080KeepsItsLayout)
{
    // Taken where the default font's line is 24 px (the nucs' font); another font lays out another page.
    if (juce::roundToInt(juce::FontOptions().getHeight() * 1.7f) != 24)
        GTEST_SKIP() << "pinned at a line of 24 px";
    tiny::TempDir temp;
    MainWindow window(temp.dir, indexIn(temp));
    openEditPage(window, temp, {1920, 1080});
    juce::String all;
    collectBounds(*window.getContentComponent(), all);
    EXPECT_EQ(editPageParts(window), "11 56 857 39;968 56 857 39;7 106 114 268;121 106 1792 268;7 381 545 401;559 381 545 401;"
                                     "1111 381 545 401;1663 381 250 401;1672 721 232 52;7 789 279 264;293 789 279 128;"
                                     "293 924 279 129;1551 789 177 264;1735 789 178 264;");
    EXPECT_EQ(all.hashCode64(), 4225204309274669298LL) << all;
}

// On small displays the workflow row gives its height back to the lanes and the HOTCUES pads (2026-12-18; at 1366x768
// they were 32 and 23 px high, M and S 12): at 1366x768 a lane and a pad at least about a full key high. At every
// display the page's parts lie in the window, none on another.
TEST(MainWindow, OnSmallDisplaysTheLanesAndPadsTakeTheTilesHeight)
{
    const auto line = juce::roundToInt(juce::FontOptions().getHeight() * 1.7f); // MainWindow's lineHeight
    const auto fullKey = juce::roundToInt((float)line * editpage::keyLines);
    for (const auto size : {juce::Point<int>{1920, 1080}, juce::Point<int>{1600, 900}, juce::Point<int>{1366, 768},
                            juce::Point<int>{1280, 720}})
    {
        SCOPED_TRACE(size.toString());
        tiny::TempDir temp;
        MainWindow window(temp.dir, indexIn(temp));
        openEditPage(window, temp, size);
        auto& lanes = window.stemLanes(0);
        const auto lane = window.strip().rowArea(0).getHeight();
        const auto pad = window.hotCuePads(0).padArea(0).getHeight();
        std::cout << "MEASURE " << size.toString() << " lane " << lane << " pot " << lanes.pot(0).getHeight()
                  << " mute " << lanes.muteKey(0).getHeight() << " pad " << pad << " tiles "
                  << window.eventTile().getHeight() << " key " << fullKey << std::endl;
        const std::vector<juce::Component*> parts{&window.deckHeader(0), &window.strip(), &lanes,
                                                  &window.viewer(SphereView::View::top),
                                                  &window.viewer(SphereView::View::side),
                                                  &window.viewer(SphereView::View::tilt), &window.hotCuePads(0),
                                                  &window.eventTile(), &window.startTile(), &window.lengthTile(),
                                                  &window.widthTile(), &window.nextTile()};
        const auto content = window.getContentComponent()->getLocalBounds();
        for (size_t i = 0; i < parts.size(); ++i)
        {
            EXPECT_TRUE(content.contains(parts[i]->getBoundsInParent())) << i;
            for (size_t j = i + 1; j < parts.size(); ++j)
                EXPECT_FALSE(parts[i]->getBoundsInParent().intersects(parts[j]->getBoundsInParent())) << i << " on " << j;
        }
        if (size.y > 768)
            continue;
        EXPECT_GE(lane, size.y == 768 ? fullKey : juce::roundToInt(0.9f * (float)fullKey)) << "a lane";
        EXPECT_GE(pad, juce::roundToInt(0.9f * (float)fullKey)) << "a pad";
        EXPECT_GE(lanes.muteKey(0).getHeight(), juce::roundToInt(0.4f * (float)fullKey)) << "M and S";
    }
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
// panel and the strip (the viewers show every stem in full); a stem key of another stem clears that selection.
TEST(MainWindow, TunesWiringSelectsStemFromStrip)
{
    tiny::TempDir temp;
    MainWindow window(temp.dir, indexIn(temp));
    window.tabBar().select(tabs::Tab::edit); // the editor's page (PLAY is the dual view)
    window.showTrack(trackWith(temp, {tiny::shot(1, 2.0)})); // stem 2 at 1.5 s
    auto& strip = window.strip();
    auto& panel = window.eventPanel();
    EXPECT_EQ(panel.selectedStem(), 0);
    EXPECT_EQ(strip.selectedStem(), 0);

    strip.clickAt({strip.xForSeconds(1.5), (float)strip.rowArea(1).getCentreY()});
    ASSERT_EQ(window.document()->selected(), 0);
    EXPECT_EQ(panel.selectedStem(), 1);
    EXPECT_TRUE(panel.stemKey(1).getToggleState());
    EXPECT_EQ(strip.selectedStem(), 1) << "the strip highlights the stem's markers";

    panel.chooseStem(3);
    EXPECT_EQ(window.document()->selected(), -1) << "another stem's key clears the selection";
    EXPECT_EQ(strip.selectedEvent(), -1);
    EXPECT_EQ(strip.selectedStem(), 3);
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
    auto& sphere = window.viewer(SphereView::View::top);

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
    for (const auto& event : events)
        if (event.stem == 0)
            EXPECT_EQ(event.azimuth, -20.0) << "the other stem's Pos set is untouched";
    EXPECT_EQ(window.document()->selected(), onStem2);
    EXPECT_EQ(panel.selectedStem(), 2);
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
    EXPECT_TRUE(window.viewer(SphereView::View::top).recArmed());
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

// The shot's tiles never change their fields (decided 2026-12-12): with a shot selected they show and edit that
// shot; with nothing selected they show and edit the defaults for the next new shot, their names saying (NEW).
// + NEW (SHOT chosen) puts the defaults into the shot it adds.
TEST(MainWindow, TheSettingsBoxEditsTheSelectedShotOrTheNextNewOne)
{
    using Azimuth = ShotSettings::Azimuth;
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
    EXPECT_TRUE(box.azimuthKey(Azimuth::circleRight).getToggleState()) << "the default pattern lit";
    EXPECT_TRUE(box.azimuthKey(Azimuth::scatter).isEnabled()) << "the defaults can be edited";

    auto& length = window.lengthTile();
    EXPECT_TRUE(length.caption().contains("(NEW)")) << length.caption();
    box.azimuthKey(Azimuth::circleLeft).onClick();
    length.pot().setValue(5.0, juce::sendNotificationSync); // the last of 1/4 1/2 1 2 4 8
    EXPECT_TRUE(box.azimuthKey(Azimuth::circleLeft).getToggleState());
    EXPECT_EQ(length.lengthText(), "8 BARS");
    EXPECT_FALSE(window.document()->canUndo()) << "a default is no edit";

    window.eventTile().newKey().onClick();
    ASSERT_EQ(window.document()->events().size(), 1u);
    const auto added = window.document()->events()[0];
    EXPECT_EQ(added.shape, a3t::Shape::orbit);
    EXPECT_DOUBLE_EQ(added.bars, 8.0);
    EXPECT_TRUE(added.reversed) << "CIRCLE left";
    EXPECT_EQ(window.document()->selected(), 0) << "the new shot is selected";
    EXPECT_FALSE(box.shown().isNew);
    EXPECT_FALSE(box.captions()[0].contains("(NEW)"));
    EXPECT_FALSE(length.caption().contains("(NEW)"));

    box.speedPot().setValue((double)a3t::indexOf(a3t::NoteValue::eighth), juce::sendNotificationSync);
    box.azimuthKey(Azimuth::steady).onClick();
    const auto steady = window.document()->events()[0];
    EXPECT_EQ(steady.shape, a3t::Shape::rise) << "selected: a tap edits the shot";
    EXPECT_FALSE(steady.reversed);
    EXPECT_EQ(steady.speed, a3t::defaultRate(a3t::Shape::rise));
    EXPECT_EQ(steady.elevDepth, std::optional<double>(0.0)) << "the height held as it was";
    window.eventTile().undoKey().onClick();
    const auto undone = window.document()->events()[0];
    EXPECT_EQ(undone.shape, a3t::Shape::orbit) << "the key's four fields are one undo step";
    EXPECT_TRUE(undone.reversed);
    EXPECT_EQ(undone.speed, a3t::NoteValue::eighth);
    EXPECT_FALSE(undone.elevDepth.has_value());

    window.document()->select(-1);
    window.eventPanel().refresh();
    window.refreshTransport();
    EXPECT_TRUE(box.shown().isNew);
    EXPECT_TRUE(box.azimuthKey(Azimuth::circleLeft).getToggleState()) << "the defaults as they were left";
}

// Feedback 2026-12-18: 5 SPEED is gone, its pot sits in 4 AZIMUTH beside the patterns, over STEADY and NEW SEED; the
// 1/2x and 2x keys went with the tile. Since 2026-12-20 the pot spans the note values (1/32T to 8 bars), a double-tap
// gives the shape's default (a lap a bar).
TEST(MainWindow, TheSpeedPotLivesInAzimuth)
{
    using Azimuth = ShotSettings::Azimuth;
    tiny::TempDir temp;
    MainWindow window(temp.dir, indexIn(temp));
    window.tabBar().select(tabs::Tab::edit);
    window.setSize(1440, 900);
    tiny::Spec spec;
    spec.events = {tiny::shot(0, 2.0)};
    window.openFile(tiny::write(temp.dir, "speed", spec));
    ASSERT_TRUE(uitest::pumpUntil([&] { return window.session().track() != nullptr && !window.session().loading(); }));
    window.refreshTransport();
    auto& box = window.shotSettings();
    EXPECT_EQ(box.captions(), juce::StringArray({"AZIMUTH (NEW)", "ELEVATION (NEW)"})) << "no SPEED tile";
    const auto azimuth = box.tileArea(0);
    EXPECT_TRUE(azimuth.contains(box.speedPot().getBounds())) << "the pot in AZIMUTH";
    EXPECT_GT(box.speedPot().getX(), box.azimuthKey(Azimuth::circleLeft).getRight()) << "beside the patterns";
    EXPECT_LT(box.speedPot().getBottom(), box.azimuthKey(Azimuth::steady).getY()) << "over STEADY and NEW SEED";
    EXPECT_TRUE(azimuth.contains(box.newSeedKey().getBounds())) << "NEW SEED stays";

    EXPECT_EQ(box.speedText(), "1 bar");
    box.speedPot().setValue((double)a3t::allNoteValues().size() - 1.0, juce::sendNotificationSync);
    EXPECT_EQ(box.speedText(), "8 bars") << "the pot steps through the note values";
    box.speedPot().setValue(0.0, juce::sendNotificationSync);
    EXPECT_EQ(box.speedText(), "1/32T") << "down to the shortest";
    box.speedPot().onDoubleTap();
    EXPECT_EQ(box.speedText(), "1 bar") << "a double-tap: the CIRCLE's default again";
    EXPECT_FALSE(window.document()->canUndo()) << "a default is no edit";

    window.nextTile().nextKey().onClick();
    ASSERT_EQ(window.document()->selected(), 0);
    const auto before = window.document()->events()[0].speed;
    box.speedPot().setValue((double)a3t::indexOf(a3t::NoteValue::sixteenth), juce::sendNotificationSync);
    EXPECT_EQ(window.document()->events()[0].speed, a3t::NoteValue::sixteenth) << "selected: the pot sets the shot's speed";
    window.eventTile().undoKey().onClick();
    EXPECT_EQ(window.document()->events()[0].speed, before) << "one undo step";
}

// Feedback 2026-12-18: 3 LENGTH is a pot instead of the stepper and the six keys. Its detents are the lengths 1/4 to 8
// bars, shortest first; it shows the length ("4 BARS") and where the shot ends, and sets the shot's length as the keys
// did (one undo step); a double-tap gives the default, 4 bars.
TEST(MainWindow, TheLengthPotStepsThroughThePresets)
{
    tiny::TempDir temp;
    MainWindow window(temp.dir, indexIn(temp));
    window.tabBar().select(tabs::Tab::edit);
    window.setSize(1440, 900);
    tiny::Spec spec;
    spec.events = {tiny::shot(0, 2.0)};
    window.openFile(tiny::write(temp.dir, "length", spec));
    ASSERT_TRUE(uitest::pumpUntil([&] { return window.session().track() != nullptr && !window.session().loading(); }));
    window.refreshTransport();
    auto& length = window.lengthTile();
    const auto presets = LengthTile::presets();
    ASSERT_EQ(presets, (std::vector<double>{0.25, 0.5, 1.0, 2.0, 4.0, 8.0}));
    EXPECT_EQ(ShotSettings::lengthPresets(), presets) << "one set";
    auto& pot = length.pot();
    EXPECT_DOUBLE_EQ(pot.getMinimum(), 0.0);
    EXPECT_DOUBLE_EQ(pot.getMaximum(), (double)presets.size() - 1.0) << "a detent a preset";
    EXPECT_DOUBLE_EQ(pot.getInterval(), 1.0);
    EXPECT_DOUBLE_EQ(pot.getValue(), 4.0) << "4 bars, the default";
    EXPECT_EQ(length.lengthText(), "4 BARS");
    EXPECT_EQ(length.caption(), "LENGTH (NEW)");

    window.nextTile().nextKey().onClick();
    ASSERT_EQ(window.document()->selected(), 0);
    EXPECT_EQ(length.caption(), "LENGTH");
    EXPECT_TRUE(length.footText().startsWith("ends ")) << length.footText();
    for (size_t i = 0; i < presets.size(); ++i)
    {
        pot.setValue((double)i, juce::sendNotificationSync);
        EXPECT_DOUBLE_EQ(window.document()->events()[0].bars, presets[i]) << i;
        EXPECT_EQ(length.lengthText(), ShotKeys::lengthName(presets[i])) << i;
    }
    window.eventTile().undoKey().onClick();
    EXPECT_DOUBLE_EQ(window.document()->events()[0].bars, 4.0) << "a detent is one undo step";
    pot.setValue(0.0, juce::sendNotificationSync);
    pot.onDoubleTap();
    EXPECT_DOUBLE_EQ(window.document()->events()[0].bars, 4.0) << "a double-tap: 4 bars again";
}

// Feedback 2026-12-18: the small polar viewer is out of 2 START POSITION (the three viewers under the lanes show the
// stems); its AZIMUTH and ELEVATION pots stay, side by side in the half-high tile.
TEST(MainWindow, StartPositionHasNoViewerOnlyItsPots)
{
    tiny::TempDir temp;
    MainWindow window(temp.dir, indexIn(temp));
    window.tabBar().select(tabs::Tab::edit);
    window.setSize(1440, 900);
    window.showTrack(trackWith(temp, {}));
    auto& start = window.startTile();
    for (auto* child : start.getChildren())
        EXPECT_EQ(dynamic_cast<SphereView*>(child), nullptr) << "no viewer in the tile";
    const auto local = start.getLocalBounds();
    EXPECT_TRUE(local.contains(start.azimuthPot().getBounds()));
    EXPECT_TRUE(local.contains(start.elevationPot().getBounds()));
    EXPECT_LT(start.azimuthPot().getRight(), start.elevationPot().getX()) << "side by side";
    EXPECT_EQ(start.azimuthPot().getY(), start.elevationPot().getY());
}

// 6 ELEVATION (decided 2026-12-18): LIFT, SWELL, HIGH, DIVE and STEADY are values of the height fields, the RATE pot
// their cycles; no curve. With a shot selected a key edits it (one undo step for all its fields); with nothing selected
// it sets the next new shot's defaults.
TEST(MainWindow, TheElevationKeysEditTheSelectedShotOrTheNextNewOne)
{
    using Elevation = ShotSettings::Elevation;
    tiny::TempDir temp;
    MainWindow window(temp.dir, indexIn(temp));
    window.tabBar().select(tabs::Tab::edit);
    window.setSize(1440, 900);
    window.openFile(tiny::write(temp.dir, "height", {}));
    ASSERT_TRUE(uitest::pumpUntil([&] { return window.session().track() != nullptr && !window.session().loading(); }));
    window.refreshTransport();
    auto& box = window.shotSettings();
    EXPECT_TRUE(box.elevationKey(Elevation::steady).getToggleState()) << "nothing set on CIRCLE: the height holds";
    EXPECT_EQ(box.captions().size(), 2);
    EXPECT_TRUE(box.captions()[1].startsWith("ELEVATION"));

    box.elevationKey(Elevation::lift).onClick();
    box.ratePot().setValue(1.0 + a3t::indexOf(a3t::NoteValue::twoBars), juce::sendNotificationSync); // after SHOT, the note values
    EXPECT_TRUE(box.elevationKey(Elevation::lift).getToggleState());
    EXPECT_EQ(box.rateText(), "2 bars");
    EXPECT_FALSE(window.document()->canUndo()) << "defaults are no edit";

    window.eventTile().newKey().onClick();
    ASSERT_EQ(window.document()->events().size(), 1u);
    const auto added = window.document()->events()[0];
    EXPECT_FALSE(added.elevBase.has_value());
    EXPECT_EQ(added.elevDepth, std::optional<double>(30.0));
    EXPECT_EQ(added.elevRate, a3t::NoteValue::twoBars);
    EXPECT_FALSE(added.elevInvert);

    box.elevationKey(Elevation::dive).onClick();
    const auto dive = window.document()->events()[0];
    EXPECT_EQ(dive.elevBase, std::optional<double>(60.0)) << "selected: a key edits the shot";
    EXPECT_EQ(dive.elevDepth, std::optional<double>(60.0));
    EXPECT_TRUE(dive.elevInvert);
    EXPECT_EQ(dive.elevRate, a3t::NoteValue::twoBars) << "a preset leaves the rate";
    window.eventTile().undoKey().onClick();
    const auto undone = window.document()->events()[0];
    EXPECT_FALSE(undone.elevBase.has_value()) << "base, depth and invert in one undo step";
    EXPECT_EQ(undone.elevDepth, std::optional<double>(30.0));
    EXPECT_FALSE(undone.elevInvert);
    EXPECT_TRUE(box.elevationKey(Elevation::lift).getToggleState());

    box.elevationKey(Elevation::steady).onClick();
    const auto steady = window.document()->events()[0];
    EXPECT_FALSE(steady.elevBase.has_value());
    EXPECT_EQ(steady.elevDepth, std::optional<double>(0.0));
    EXPECT_FALSE(steady.elevRate.has_value()) << "STEADY: once a shot";
    EXPECT_FALSE(steady.elevInvert);
    box.ratePot().setValue(1.0 + a3t::indexOf(a3t::NoteValue::quarter), juce::sendNotificationSync);
    EXPECT_EQ(window.document()->events()[0].elevRate, a3t::NoteValue::quarter);
    box.ratePot().onDoubleTap();
    EXPECT_FALSE(window.document()->events()[0].elevRate.has_value()) << "a double-tap: once a shot again";
}

// A file from before the presets (a reversed CROSS with BASE 35, DEPTH 25, INVERT and RATE 2 bars) loads, shows its real
// values, keeps them until a key is pressed, and the keys take it over.
TEST(MainWindow, AShotWithOldHeightValuesLoadsAndStaysEditable)
{
    using Azimuth = ShotSettings::Azimuth;
    using Elevation = ShotSettings::Elevation;
    tiny::TempDir temp;
    MainWindow window(temp.dir, indexIn(temp));
    window.tabBar().select(tabs::Tab::edit);
    window.setSize(1366, 768);
    auto old = tiny::shot(0, 2.0);
    old.shape = a3t::Shape::ping;
    old.reversed = true;
    old.elevBase = 35.0;
    old.elevDepth = 25.0;
    old.elevInvert = true;
    old.elevRate = a3t::NoteValue::twoBars;
    tiny::Spec spec;
    spec.events = {old};
    window.openFile(tiny::write(temp.dir, "old", spec));
    ASSERT_TRUE(uitest::pumpUntil([&] { return window.session().track() != nullptr && !window.session().loading(); }));
    window.refreshTransport();
    window.nextTile().nextKey().onClick();
    ASSERT_EQ(window.document()->selected(), 0);
    auto& box = window.shotSettings();
    EXPECT_TRUE(box.azimuthKey(Azimuth::cross).getToggleState());
    for (auto key : {Elevation::lift, Elevation::swell, Elevation::high, Elevation::dive, Elevation::steady})
        EXPECT_FALSE(box.elevationKey(key).getToggleState()) << box.elevationKey(key).getButtonText();
    EXPECT_TRUE(box.elevationFoot().contains("35")) << box.elevationFoot();
    const auto loaded = window.document()->events()[0];
    EXPECT_EQ(loaded.elevBase, std::optional<double>(35.0)) << "nothing rewritten by showing it";
    EXPECT_TRUE(loaded.reversed);

    box.elevationKey(Elevation::swell).onClick();
    const auto swell = window.document()->events()[0];
    EXPECT_FALSE(swell.elevBase.has_value());
    EXPECT_EQ(swell.elevDepth, std::optional<double>(60.0));
    EXPECT_FALSE(swell.elevInvert);
    EXPECT_EQ(swell.elevRate, a3t::NoteValue::twoBars);
    EXPECT_TRUE(swell.reversed) << "the azimuth is the other tile's";
    box.azimuthKey(Azimuth::circleRight).onClick();
    EXPECT_EQ(window.document()->events()[0].shape, a3t::Shape::orbit);
    EXPECT_FALSE(window.document()->events()[0].reversed);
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
    window.eventTile().newKey().onClick();
    ASSERT_EQ(window.document()->events().size(), 1u);
    EXPECT_DOUBLE_EQ(window.document()->events()[0].beat, 2.0);
    window.quantize().setOn(false);
    window.eventPanel().chooseStem(1);
    window.eventTile().newKey().onClick();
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
    window.eventTile().undoKey().onClick();
    ASSERT_EQ(window.document()->events().size(), 1u) << "undoable";

    strip.clickAt(onTheBlock);
    EXPECT_EQ(window.document()->selected(), 0) << "a plain tap selects";
    EXPECT_EQ(window.document()->events().size(), 1u);
    window.eventTile().deleteKey().onClick();
    EXPECT_TRUE(window.document()->events().empty()) << "DELETE deletes the selected one";
    window.eventTile().undoKey().onClick();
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

// The workflow row (mockup tunes-edit-workflow, 2026-12-17): + NEW adds a shot, DUPLICATE copies the selected
// event to where it ends, NEXT and PREV walk the events in order and say which one is selected.
TEST(MainWindow, TheWorkflowRowAddsDuplicatesAndWalksTheEvents)
{
    tiny::TempDir temp;
    MainWindow window(temp.dir, indexIn(temp));
    window.setSize(1920, 1080);
    window.tabBar().select(tabs::Tab::edit);
    tiny::Spec spec;
    spec.events = {tiny::shot(0, 2.0), tiny::shot(1, 8.0)};
    window.openFile(tiny::write(temp.dir, "workflow", spec));
    ASSERT_TRUE(uitest::pumpUntil([&] { return window.session().track() != nullptr && !window.session().loading(); }));
    window.refreshTransport();
    auto& next = window.nextTile();
    EXPECT_EQ(next.countText(), "2 events");
    auto& player = window.session().decks().deck(window.session().transport().selected()).player();
    next.nextKey().onClick();
    EXPECT_EQ(window.document()->selected(), 0) << "NEXT from none: the first";
    EXPECT_NEAR(player.getPosition(), 1.5, 0.02) << "the playhead to its beat (beat 2 at 1.5 s)";
    EXPECT_EQ(next.countText(), "event 1 of 2");
    EXPECT_TRUE(next.nextText().contains("Stem 2")) << next.nextText();
    next.nextKey().onClick();
    EXPECT_EQ(window.document()->selected(), 1);
    EXPECT_FALSE(next.nextKey().isEnabled()) << "the last: nothing next";
    next.prevKey().onClick();
    EXPECT_EQ(window.document()->selected(), 0);

    auto& tile = window.eventTile();
    EXPECT_TRUE(tile.statusText().startsWith("Stem 1")) << tile.statusText();
    tile.duplicateKey().onClick();
    ASSERT_EQ(window.document()->events().size(), 3u);
    const auto& copy = window.document()->events()[(size_t)window.document()->selected()];
    EXPECT_DOUBLE_EQ(copy.beat, 2.0 + 4.0 * 4.0) << "where the 4-bar original ends";
    EXPECT_EQ(copy.stem, 0);

    window.session().transport().seekFrames(juce::int64(44100 * 1.0)); // beat 1
    window.refreshTransport();
    tile.newKey().onClick();
    ASSERT_EQ(window.document()->events().size(), 4u);
    EXPECT_EQ(window.document()->events()[(size_t)window.document()->selected()].type, a3t::EventType::shot)
        << "+ NEW adds a shot: the one kind of event the editor makes";
}

// The move bar is dissolved into tile 1 (2026-12-18): its MOVE keys move the selected event a bar or a beat, UNDO and
// REDO step through the edits, as the bar's did.
TEST(MainWindow, TileOneMovesTheSelectedEventAndUndoes)
{
    tiny::TempDir temp;
    MainWindow window(temp.dir, indexIn(temp));
    window.setSize(1920, 1080);
    window.tabBar().select(tabs::Tab::edit);
    tiny::Spec spec;
    spec.seconds = 12.0;
    spec.events = {tiny::shot(0, 8.0)};
    window.openFile(tiny::write(temp.dir, "move", spec));
    ASSERT_TRUE(uitest::pumpUntil([&] { return window.session().track() != nullptr && !window.session().loading(); }));
    window.refreshTransport();
    auto& tile = window.eventTile();
    using Move = EventTile::Move;
    EXPECT_FALSE(tile.moveKey(Move::barForward).isEnabled()) << "nothing selected: nothing to move";
    EXPECT_FALSE(tile.undoKey().isEnabled());
    EXPECT_EQ(tile.statusText(), EventTile::nothingSelected);

    window.nextTile().nextKey().onClick();
    ASSERT_EQ(window.document()->selected(), 0);
    ASSERT_TRUE(tile.moveKey(Move::barForward).isEnabled());
    EXPECT_TRUE(tile.statusText().contains("Shot")) << tile.statusText();
    const auto beat = [&window] { return window.document()->events()[(size_t)window.document()->selected()].beat; };
    tile.moveKey(Move::barForward).onClick();
    EXPECT_DOUBLE_EQ(beat(), 12.0) << "a bar of 4 later";
    tile.moveKey(Move::beatBack).onClick();
    EXPECT_DOUBLE_EQ(beat(), 11.0);
    tile.moveKey(Move::beatForward).onClick();
    tile.moveKey(Move::barBack).onClick();
    EXPECT_DOUBLE_EQ(beat(), 8.0);
    ASSERT_TRUE(tile.undoKey().isEnabled());
    EXPECT_FALSE(tile.redoKey().isEnabled());
    tile.undoKey().onClick();
    EXPECT_DOUBLE_EQ(beat(), 12.0) << "UNDO takes the last move back";
    ASSERT_TRUE(tile.redoKey().isEnabled());
    tile.redoKey().onClick();
    EXPECT_DOUBLE_EQ(beat(), 8.0) << "REDO does it again";
}

// One kind of event (2026-12-18): a file's position-only and width-only events still load, show and select; + NEW
// makes a shot whatever is selected.
TEST(MainWindow, PositionAndWidthEventsInAFileStillShow)
{
    tiny::TempDir temp;
    MainWindow window(temp.dir, indexIn(temp));
    window.setSize(1920, 1080);
    window.tabBar().select(tabs::Tab::edit);
    a3t::Event position;
    position.type = a3t::EventType::setpos;
    position.stem = 0;
    position.beat = 2.0;
    position.azimuth = 40.0;
    a3t::Event width;
    width.type = a3t::EventType::setwidth;
    width.stem = 1;
    width.beat = 4.0;
    width.width = 90.0;
    tiny::Spec spec;
    spec.seconds = 6.0;
    spec.events = {position, width};
    window.openFile(tiny::write(temp.dir, "legacy", spec));
    ASSERT_TRUE(uitest::pumpUntil([&] { return window.session().track() != nullptr && !window.session().loading(); }));
    window.refreshTransport();
    ASSERT_EQ(window.document()->events().size(), 2u);
    auto& tile = window.eventTile();
    window.nextTile().nextKey().onClick();
    ASSERT_EQ(window.document()->selected(), 0);
    EXPECT_TRUE(tile.statusText().contains("Position")) << tile.statusText();
    EXPECT_TRUE(tile.moveKey(EventTile::Move::barForward).isEnabled()) << "it can be moved";
    window.nextTile().nextKey().onClick();
    ASSERT_EQ(window.document()->selected(), 1);
    EXPECT_TRUE(tile.statusText().contains("Width")) << tile.statusText();
    EXPECT_TRUE(tile.deleteKey().isEnabled());

    window.session().transport().seekFrames(juce::int64(44100 * 1.0)); // beat 1
    window.refreshTransport();
    tile.newKey().onClick();
    ASSERT_EQ(window.document()->events().size(), 3u);
    EXPECT_EQ(window.document()->events()[(size_t)window.document()->selected()].type, a3t::EventType::shot)
        << "+ NEW a shot, though a width was selected";
}

// START POSITION sets where a selected position starts (pots and the small sphere), a drag one undo step; for a shot
// it sets the position event at the shot's beat (made there if none sits there). A double-tap on a pot resets it to 0.
// No REC PATH key (decided 2026-12-17): 3D REC is armed with the page.
TEST(MainWindow, StartPositionSetsAPositionsStart)
{
    tiny::TempDir temp;
    MainWindow window(temp.dir, indexIn(temp));
    window.setSize(1920, 1080);
    window.tabBar().select(tabs::Tab::edit);
    tiny::Spec spec;
    spec.events = {tiny::shot(0, 2.0)};
    window.openFile(tiny::write(temp.dir, "start", spec));
    ASSERT_TRUE(uitest::pumpUntil([&] { return window.session().track() != nullptr && !window.session().loading(); }));
    window.refreshTransport();
    auto& start = window.startTile();
    window.nextTile().nextKey().onClick();
    ASSERT_TRUE(start.azimuthPot().isEnabled()) << "a shot: its start can be set too";
    start.azimuthPot().setValue(45.0, juce::sendNotificationSync);
    ASSERT_EQ(window.document()->events().size(), 2u) << "a position made at the shot's beat";
    const auto posIndex = window.document()->indexAt(0, 2.0, a3t::EventType::setpos);
    ASSERT_GE(posIndex, 0);
    EXPECT_DOUBLE_EQ(window.document()->events()[(size_t)posIndex].azimuth, 45.0);
    EXPECT_EQ(window.document()->events()[(size_t)window.document()->selected()].type, a3t::EventType::shot)
        << "the shot stays selected";
    start.elevationPot().setValue(15.0, juce::sendNotificationSync);
    EXPECT_EQ(window.document()->events().size(), 2u) << "the one there is edited, no second";
    EXPECT_DOUBLE_EQ(window.document()->events()[(size_t)posIndex].elevation, 15.0);
    start.elevationPot().setValue(-25.0, juce::sendNotificationSync);
    EXPECT_DOUBLE_EQ(window.document()->events()[(size_t)posIndex].elevation, -25.0) << "below the horizon";
    EXPECT_EQ(start.elevationText(), "-25" + juce::String::fromUTF8("\xc2\xb0"));
    start.azimuthPot().onDoubleTap();
    EXPECT_DOUBLE_EQ(window.document()->events()[(size_t)posIndex].azimuth, 0.0) << "a double-tap resets";

    window.session().transport().seekFrames(juce::int64(44100 * 1.0)); // beat 1
    window.refreshTransport();
    a3t::Event position; // a position as a file brings it (2026-12-18: + NEW makes shots only)
    position.type = a3t::EventType::setpos;
    position.stem = 0;
    position.beat = 1.0;
    const auto inserted = window.document()->insertEvent(position);
    ASSERT_TRUE(inserted.ok());
    window.document()->select(inserted.index);
    window.eventPanel().refresh();
    window.refreshTransport();
    ASSERT_TRUE(start.azimuthPot().isEnabled());
    start.onGesture(StartTile::Gesture::begin);
    start.azimuthPot().setValue(30.0, juce::sendNotificationSync);
    start.elevationPot().setValue(20.0, juce::sendNotificationSync);
    start.onGesture(StartTile::Gesture::end);
    const auto& pos = window.document()->events()[(size_t)window.document()->selected()];
    EXPECT_DOUBLE_EQ(pos.azimuth, 30.0);
    EXPECT_DOUBLE_EQ(pos.elevation, 20.0);
    EXPECT_EQ(start.azimuthText(), "30" + juce::String::fromUTF8("\xc2\xb0"));
    window.eventTile().undoKey().onClick();
    const auto& undone = window.document()->events()[(size_t)window.document()->selected()];
    EXPECT_DOUBLE_EQ(undone.azimuth, 0.0) << "the gesture was one undo step";
    EXPECT_DOUBLE_EQ(undone.elevation, 0.0);
    EXPECT_TRUE(window.eventPanel().recArmed()) << "3D REC armed with the page, no key";
}

// Decided 2026-12-17 (review M3): a position reset at the shot's beat holds its position slot; START POSITION on
// the shot replaces it with a position event (the drag is heard; undo brings the reset back).
TEST(MainWindow, StartPositionOnAShotReplacesAResetAtItsBeat)
{
    tiny::TempDir temp;
    MainWindow window(temp.dir, indexIn(temp));
    window.setSize(1920, 1080);
    window.tabBar().select(tabs::Tab::edit);
    a3t::Event reset;
    reset.type = a3t::EventType::resetpos;
    reset.stem = 0;
    reset.beat = 2.0;
    tiny::Spec spec;
    spec.events = {reset, tiny::shot(0, 2.0)};
    window.openFile(tiny::write(temp.dir, "reset", spec));
    ASSERT_TRUE(uitest::pumpUntil([&] { return window.session().track() != nullptr && !window.session().loading(); }));
    window.refreshTransport();
    window.nextTile().nextKey().onClick(); // the reset (position sorts before shot)
    window.nextTile().nextKey().onClick(); // the shot
    ASSERT_EQ(window.document()->events()[(size_t)window.document()->selected()].type, a3t::EventType::shot);
    auto& start = window.startTile();
    start.onGesture(StartTile::Gesture::begin);
    start.azimuthPot().setValue(45.0, juce::sendNotificationSync);
    start.elevationPot().setValue(15.0, juce::sendNotificationSync);
    start.onGesture(StartTile::Gesture::end);
    ASSERT_EQ(window.document()->events().size(), 2u) << "the slot's one event replaced, none added";
    const auto at = window.document()->indexAt(0, 2.0, a3t::EventType::setpos);
    ASSERT_GE(at, 0);
    const auto& position = window.document()->events()[(size_t)at];
    EXPECT_EQ(position.type, a3t::EventType::setpos) << "a position, not a reset";
    EXPECT_DOUBLE_EQ(position.azimuth, 45.0);
    EXPECT_DOUBLE_EQ(position.elevation, 15.0);
    EXPECT_EQ(window.document()->events()[(size_t)window.document()->selected()].type, a3t::EventType::shot);
    window.eventTile().undoKey().onClick();
    EXPECT_EQ(window.document()->events()[(size_t)window.document()->indexAt(0, 2.0, a3t::EventType::setpos)].type,
              a3t::EventType::resetpos)
        << "the drag was one undo step: the reset is back";
}

namespace
{
// The stem's width events, as (type, beat, width; 0 for a reset).
std::vector<std::tuple<a3t::EventType, double, double>> widthEventsOf(const EventDocument& document, int stem)
{
    std::vector<std::tuple<a3t::EventType, double, double>> out;
    for (const auto& e : document.events())
        if (e.stem == stem && (e.type == a3t::EventType::setwidth || e.type == a3t::EventType::resetwidth))
            out.emplace_back(e.type, e.beat, e.type == a3t::EventType::setwidth ? e.width : 0.0);
    return out;
}

std::tuple<a3t::EventType, double, double> setAt(double beat, double width)
{
    return {a3t::EventType::setwidth, beat, width};
}

std::tuple<a3t::EventType, double, double> resetAt(double beat)
{
    return {a3t::EventType::resetwidth, beat, 0.0};
}

void selectShot(MainWindow& window, int stem, double beat)
{
    const auto index = window.document()->indexAt(stem, beat, a3t::EventType::shot);
    ASSERT_GE(index, 0) << beat;
    window.document()->select(index);
    window.eventPanel().refresh();
    window.refreshTransport();
}

float laneWidth(MainWindow& window, int deck, int stem)
{
    return window.session().decks().deck(deck).spatialPorts().settings().width[(size_t)stem].load();
}

const juce::String degreeSign = juce::String::fromUTF8("\xc2\xb0");
} // namespace

// 7 WIDTH between 6 and 8 (decided 2026-12-18): its pot gives the selected shot a width of its own, a setwidth at the
// shot's start and a resetwidth where it ends (after it the stem has its lane's width again); one turn one undo step;
// a double-tap gives the lane's back (both gone).
TEST(MainWindow, TheWidthPotGivesTheSelectedShotAWidthUntilItsEnd)
{
    tiny::TempDir temp;
    MainWindow window(temp.dir, indexIn(temp));
    window.setSize(1920, 1080);
    window.tabBar().select(tabs::Tab::edit);
    tiny::Spec spec;
    spec.seconds = 20.0;
    spec.events = {tiny::shot(0, 2.0)};
    window.openFile(tiny::write(temp.dir, "width", spec));
    ASSERT_TRUE(uitest::pumpUntil([&] { return window.session().track() != nullptr && !window.session().loading(); }));
    window.refreshTransport();
    auto& tile = window.widthTile();
    EXPECT_TRUE(window.widthTile().isVisible());
    EXPECT_FALSE(tile.pot().isEnabled()) << "no shot selected";
    EXPECT_EQ(tile.valueText(), "LANE 60" + degreeSign);

    window.nextTile().nextKey().onClick();
    ASSERT_TRUE(tile.pot().isEnabled());
    tile.onGesture(WidthTile::Gesture::begin);
    tile.pot().setValue(80.0, juce::sendNotificationSync);
    tile.pot().setValue(90.0, juce::sendNotificationSync);
    tile.onGesture(WidthTile::Gesture::end);
    auto& document = *window.document();
    EXPECT_EQ(widthEventsOf(document, 0), (std::vector{setAt(2.0, 90.0), resetAt(18.0)})) << "4 bars of 4 from beat 2";
    EXPECT_EQ(document.events()[(size_t)document.selected()].type, a3t::EventType::shot) << "the shot stays selected";
    EXPECT_EQ(tile.valueText(), "90" + degreeSign);
    EXPECT_TRUE(tile.footText().startsWith("to ")) << tile.footText();

    window.eventTile().undoKey().onClick();
    EXPECT_TRUE(widthEventsOf(document, 0).empty()) << "the turn was one undo step";
    window.eventTile().redoKey().onClick();
    EXPECT_EQ(widthEventsOf(document, 0).size(), 2u);
    selectShot(window, 0, 2.0);
    tile.pot().onDoubleTap();
    EXPECT_TRUE(widthEventsOf(document, 0).empty()) << "a double-tap: the lane's width, no pair";
    EXPECT_EQ(tile.valueText(), "LANE 60" + degreeSign);
    EXPECT_EQ(document.events()[(size_t)document.selected()].type, a3t::EventType::shot);
}

// The pair goes with the shot: LENGTH moves the reset, MOVE both, DUPLICATE gives the copy the width, DELETE takes
// the shot's pair along (a reset left where the shot before it still ends).
TEST(MainWindow, TheWidthPairFollowsLengthMoveDuplicateAndDelete)
{
    tiny::TempDir temp;
    MainWindow window(temp.dir, indexIn(temp));
    window.setSize(1920, 1080);
    window.tabBar().select(tabs::Tab::edit);
    tiny::Spec spec;
    spec.seconds = 20.0;
    spec.events = {tiny::shot(0, 2.0)};
    window.openFile(tiny::write(temp.dir, "follow", spec));
    ASSERT_TRUE(uitest::pumpUntil([&] { return window.session().track() != nullptr && !window.session().loading(); }));
    window.refreshTransport();
    window.nextTile().nextKey().onClick();
    window.widthTile().pot().setValue(90.0, juce::sendNotificationSync);
    auto& document = *window.document();
    ASSERT_EQ(widthEventsOf(document, 0), (std::vector{setAt(2.0, 90.0), resetAt(18.0)}));

    window.lengthTile().pot().setValue(3.0, juce::sendNotificationSync); // 2 bars
    EXPECT_EQ(widthEventsOf(document, 0), (std::vector{setAt(2.0, 90.0), resetAt(10.0)})) << "LENGTH: the reset";

    window.eventTile().moveKey(EventTile::Move::barForward).onClick();
    EXPECT_EQ(widthEventsOf(document, 0), (std::vector{setAt(6.0, 90.0), resetAt(14.0)})) << "MOVE: both";
    EXPECT_EQ(document.events()[(size_t)document.selected()].type, a3t::EventType::shot);
    window.eventTile().undoKey().onClick();
    EXPECT_EQ(widthEventsOf(document, 0), (std::vector{setAt(2.0, 90.0), resetAt(10.0)})) << "one undo step";
    window.eventTile().redoKey().onClick();
    selectShot(window, 0, 6.0);

    window.eventTile().duplicateKey().onClick();
    EXPECT_EQ(widthEventsOf(document, 0), (std::vector{setAt(6.0, 90.0), setAt(14.0, 90.0), resetAt(22.0)}))
        << "DUPLICATE: the copy has the width";
    ASSERT_DOUBLE_EQ(document.events()[(size_t)document.selected()].beat, 14.0);

    window.eventTile().deleteKey().onClick();
    EXPECT_EQ(widthEventsOf(document, 0), (std::vector{setAt(6.0, 90.0), resetAt(14.0)}))
        << "DELETE: the copy's pair gone, the original's reset back";
    selectShot(window, 0, 6.0);
    window.eventTile().deleteKey().onClick();
    EXPECT_TRUE(widthEventsOf(document, 0).empty());
    EXPECT_EQ(document.events().size(), 0u);
    window.eventTile().undoKey().onClick();
    EXPECT_EQ(widthEventsOf(document, 0).size(), 2u) << "the shot and its pair come back in one step";
}

// DUPLICATE INVERTED (2026-12-18): the selected shot's copy where it ends runs back: a half-lap ORBIT goes on from
// where it ended (its start position, which tile 2 shows) the other way round, the stem stands on its default again
// after it, the copy has the shot's width; one undo step.
TEST(MainWindow, DuplicateInvertedRunsTheShotBack)
{
    tiny::TempDir temp;
    MainWindow window(temp.dir, indexIn(temp));
    window.setSize(1920, 1080);
    window.tabBar().select(tabs::Tab::edit);
    tiny::Spec spec;
    spec.seconds = 20.0;
    auto shot = tiny::shot(0, 2.0);
    shot.speed = a3t::NoteValue::fourBars; // half a lap in the 2-bar shot
    shot.bars = 2.0;
    spec.events = {shot};
    window.openFile(tiny::write(temp.dir, "inverted", spec));
    ASSERT_TRUE(uitest::pumpUntil([&] { return window.session().track() != nullptr && !window.session().loading(); }));
    window.refreshTransport();
    auto& tile = window.eventTile();
    EXPECT_FALSE(tile.invertedKey().isEnabled()) << "nothing selected";
    window.nextTile().nextKey().onClick();
    window.widthTile().pot().setValue(90.0, juce::sendNotificationSync);
    auto& document = *window.document();
    const auto before = document.events();
    ASSERT_TRUE(tile.invertedKey().isEnabled());

    tile.invertedKey().onClick();
    const auto& copy = document.events()[(size_t)document.selected()];
    EXPECT_EQ(copy.type, a3t::EventType::shot);
    EXPECT_DOUBLE_EQ(copy.beat, 10.0) << "where the 2-bar original ends";
    EXPECT_TRUE(copy.reversed);
    const auto start = document.indexAt(0, 10.0, a3t::EventType::setpos);
    ASSERT_GE(start, 0);
    EXPECT_NEAR(std::abs(document.events()[(size_t)start].azimuth), 180.0, 1e-3) << "half a lap on from 0";
    EXPECT_NEAR(std::abs(window.startTile().azimuthPot().getValue()), 180.0, 1e-3) << "tile 2 shows it";
    const auto end = document.indexAt(0, 18.0, a3t::EventType::resetpos);
    ASSERT_GE(end, 0);
    EXPECT_EQ(document.events()[(size_t)end].type, a3t::EventType::resetpos) << "back on the stem's default";
    EXPECT_EQ(widthEventsOf(document, 0), (std::vector{setAt(2.0, 90.0), setAt(10.0, 90.0), resetAt(18.0)}))
        << "the copy has the width";

    tile.undoKey().onClick();
    EXPECT_EQ(document.events(), before) << "one undo step";
}

// MOVE takes the shot's start position (the setpos at its beat, tile 2) along with the shot and its width pair, all
// one undo step.
TEST(MainWindow, MoveTakesTheShotsStartPositionAndWidthAlong)
{
    tiny::TempDir temp;
    MainWindow window(temp.dir, indexIn(temp));
    window.setSize(1920, 1080);
    window.tabBar().select(tabs::Tab::edit);
    a3t::Event start;
    start.type = a3t::EventType::setpos;
    start.stem = 0;
    start.beat = 2.0;
    start.azimuth = 45.0;
    tiny::Spec spec;
    spec.seconds = 20.0;
    spec.events = {start, tiny::shot(0, 2.0)};
    window.openFile(tiny::write(temp.dir, "move", spec));
    ASSERT_TRUE(uitest::pumpUntil([&] { return window.session().track() != nullptr && !window.session().loading(); }));
    window.refreshTransport();
    auto& document = *window.document();
    selectShot(window, 0, 2.0);
    window.widthTile().pot().setValue(90.0, juce::sendNotificationSync);
    ASSERT_EQ(widthEventsOf(document, 0), (std::vector{setAt(2.0, 90.0), resetAt(18.0)}));
    const auto startAt = [&](double beat) {
        const auto at = document.indexAt(0, beat, a3t::EventType::setpos);
        return at >= 0 && document.events()[(size_t)at].type == a3t::EventType::setpos
                   ? document.events()[(size_t)at].azimuth
                   : std::numeric_limits<double>::quiet_NaN();
    };

    window.eventTile().moveKey(EventTile::Move::barForward).onClick();
    EXPECT_GE(document.indexAt(0, 6.0, a3t::EventType::shot), 0);
    EXPECT_DOUBLE_EQ(startAt(6.0), 45.0) << "the start went along";
    EXPECT_TRUE(std::isnan(startAt(2.0))) << "and is gone from the old beat";
    EXPECT_EQ(widthEventsOf(document, 0), (std::vector{setAt(6.0, 90.0), resetAt(22.0)}));
    EXPECT_EQ(document.events()[(size_t)document.selected()].type, a3t::EventType::shot) << "the shot stays selected";

    window.eventTile().moveKey(EventTile::Move::beatBack).onClick();
    EXPECT_DOUBLE_EQ(startAt(5.0), 45.0) << "a beat too";
    EXPECT_EQ(widthEventsOf(document, 0), (std::vector{setAt(5.0, 90.0), resetAt(21.0)}));

    window.eventTile().undoKey().onClick();
    EXPECT_DOUBLE_EQ(startAt(6.0), 45.0) << "one undo step per move";
    window.eventTile().undoKey().onClick();
    EXPECT_GE(document.indexAt(0, 2.0, a3t::EventType::shot), 0);
    EXPECT_DOUBLE_EQ(startAt(2.0), 45.0);
    EXPECT_TRUE(std::isnan(startAt(6.0)));
    EXPECT_EQ(widthEventsOf(document, 0), (std::vector{setAt(2.0, 90.0), resetAt(18.0)}));
    EXPECT_EQ(document.events().size(), 4u);
}

// The lane's W pot (on EDIT and PLAY) is the stem's live width (decided 2026-12-18): it sets the deck's setting, which
// the stem falls back to where no width event holds, and records nothing. The viewers and WIDTH show it.
TEST(MainWindow, TheLanesWidthPotSetsTheLiveWidthAndRecordsNothing)
{
    tiny::TempDir temp;
    MainWindow window(temp.dir, indexIn(temp));
    window.setSize(1920, 1080);
    window.tabBar().select(tabs::Tab::edit);
    tiny::Spec spec;
    spec.seconds = 20.0;
    spec.events = {tiny::shot(1, 2.0)};
    window.openFile(tiny::write(temp.dir, "lane", spec));
    ASSERT_TRUE(uitest::pumpUntil([&] { return window.session().track() != nullptr && !window.session().loading(); }));
    window.refreshTransport();
    auto& lanes = window.stemLanes(0);
    lanes.widthPot(1).setValue(100.0, juce::sendNotificationSync);
    EXPECT_FLOAT_EQ(laneWidth(window, 0, 1), 100.0f);
    EXPECT_EQ(window.document()->events().size(), 1u) << "no width recorded";
    EXPECT_FALSE(window.document()->canUndo());
    window.refreshTransport();
    ASSERT_GT(window.viewerDirections().size(), 1u);
    EXPECT_FLOAT_EQ(window.viewerDirections()[1].width, 100.0f) << "the viewers: the lane's width, not 60";
    EXPECT_DOUBLE_EQ(lanes.widthPot(1).getValue(), 100.0) << "the pot shows the live width";
    selectShot(window, 1, 2.0);
    EXPECT_EQ(window.widthTile().valueText(), "LANE 100" + degreeSign);

    window.tabBar().select(tabs::Tab::play);
    window.refreshTransport();
    window.stemLanes(0).widthPot(2).setValue(30.0, juce::sendNotificationSync);
    EXPECT_FLOAT_EQ(laneWidth(window, 0, 2), 30.0f);
    EXPECT_EQ(window.document()->events().size(), 1u) << "on PLAY neither";
    window.refreshTransport();
    EXPECT_DOUBLE_EQ(window.stemLanes(0).widthPot(2).getValue(), 30.0);
}

// Only WIDTH records a width (2026-12-18): the editor panel's own width slider, hidden since EDIT's tiles took its
// controls, is not wired any more, so a drag on it records nothing on EDIT or PLAY.
TEST(MainWindow, TheHiddenPanelsWidthSliderRecordsNothing)
{
    tiny::TempDir temp;
    MainWindow window(temp.dir, indexIn(temp));
    window.setSize(1920, 1080);
    window.tabBar().select(tabs::Tab::edit);
    window.openFile(tiny::write(temp.dir, "slider", {}));
    ASSERT_TRUE(uitest::pumpUntil([&] { return window.session().track() != nullptr && !window.session().loading(); }));
    window.refreshTransport();
    for (const auto tab : {tabs::Tab::edit, tabs::Tab::play})
    {
        window.tabBar().select(tab);
        auto& panel = window.eventPanel();
        if (tab == tabs::Tab::edit)
            ASSERT_TRUE(panel.recArmed()) << "armed, so a drag would reach the window";
        panel.dragWidth(EventPanel::Gesture::begin, 90.0);
        panel.dragWidth(EventPanel::Gesture::move, 120.0);
        panel.dragWidth(EventPanel::Gesture::end, 120.0);
        EXPECT_EQ(window.document()->events().size(), 0u) << "no width recorded";
        EXPECT_FALSE(window.document()->canUndo());
    }
}

// LISTEN EVENT loops the selected event on its deck until tapped again; the deck's loop goes with the second tap.
TEST(MainWindow, ListenEventLoopsTheSelectedEvent)
{
    tiny::TempDir temp;
    MainWindow window(temp.dir, indexIn(temp));
    window.setSize(1920, 1080);
    window.tabBar().select(tabs::Tab::edit);
    tiny::Spec spec;
    spec.events = {tiny::shot(0, 2.0)};
    window.openFile(tiny::write(temp.dir, "listen", spec));
    ASSERT_TRUE(uitest::pumpUntil([&] { return window.session().track() != nullptr && !window.session().loading(); }));
    window.refreshTransport();
    auto& player = window.session().decks().deck(window.session().transport().selected()).player();
    EXPECT_FALSE(window.listenKey().isEnabled()) << "nothing selected: nothing to listen to";
    window.nextTile().nextKey().onClick();
    ASSERT_TRUE(window.listenKey().isEnabled());
    window.listenKey().onClick();
    EXPECT_TRUE(window.listenKey().getToggleState());
    ASSERT_TRUE(player.hasLoop());
    EXPECT_LT(player.getLoop().getStart(), player.getLoop().getEnd());
    window.listenKey().onClick();
    EXPECT_FALSE(window.listenKey().getToggleState());
    EXPECT_FALSE(player.hasLoop()) << "the second tap ends the loop";
    player.pause();
}

// The listen loop runs whole bars from the bar line (maintainer, 2026-12-18): a one-bar shot from beat 5 (5 to 9)
// loops beats 4 to 12. The fixture's grid: 120 bpm, first beat (a downbeat) at 0.5 s, so 2.5 s to 6.5 s.
TEST(MainWindow, ListenEventLoopsWholeBarsFromTheBarLine)
{
    tiny::TempDir temp;
    MainWindow window(temp.dir, indexIn(temp));
    window.setSize(1920, 1080);
    window.tabBar().select(tabs::Tab::edit);
    tiny::Spec spec;
    spec.seconds = 12.0;
    auto shot = tiny::shot(0, 5.0);
    shot.bars = 1.0;
    spec.events = {shot};
    window.openFile(tiny::write(temp.dir, "listen", spec));
    ASSERT_TRUE(uitest::pumpUntil([&] { return window.session().track() != nullptr && !window.session().loading(); }));
    window.refreshTransport();
    auto& player = window.session().decks().deck(window.session().transport().selected()).player();
    window.nextTile().nextKey().onClick();
    window.listenKey().onClick();
    ASSERT_TRUE(player.hasLoop());
    EXPECT_NEAR(player.getLoop().getStart(), 2.5, 1e-3) << "the bar line before the event";
    EXPECT_NEAR(player.getLoop().getEnd(), 6.5, 1e-3) << "two whole bars: the event's 5 beats rounded up to 8";
    window.listenKey().onClick();
    player.pause();
}

// Review M2: the listen loop belongs to the deck it was started on; switching decks ends it there.
TEST(MainWindow, SwitchingDecksEndsTheListenLoop)
{
    tiny::TempDir temp;
    MainWindow window(temp.dir, indexIn(temp));
    window.setSize(1920, 1080);
    window.tabBar().select(tabs::Tab::edit);
    tiny::Spec spec;
    spec.events = {tiny::shot(0, 2.0)};
    window.openFile(tiny::write(temp.dir, "listen", spec));
    ASSERT_TRUE(uitest::pumpUntil([&] { return window.session().track() != nullptr && !window.session().loading(); }));
    window.refreshTransport();
    const auto first = window.session().transport().selected();
    auto& player = window.session().decks().deck(first).player();
    window.nextTile().nextKey().onClick();
    window.listenKey().onClick();
    ASSERT_TRUE(player.hasLoop());
    window.selectDeck(1 - first);
    EXPECT_FALSE(player.hasLoop()) << "the first deck no longer loops the event";
    EXPECT_FALSE(window.listenKey().getToggleState()) << "no STOP LISTENING left for a loop on another deck";
    player.pause();
}

// ---- The thumbs-up (2026-12-21) -----------------------------------------------------------------------------------

namespace
{
juce::Colour pixelOfBlockTop(WaveformStrip& strip, int index)
{
    const auto frame = strip.createComponentSnapshot(strip.getLocalBounds());
    const auto block = strip.blockBounds(index);
    return frame.getPixelAt(juce::roundToInt(block.getCentreX()), juce::roundToInt(block.getY()) + 1);
}
} // namespace

// GOOD marks the selected event, one undo step: UNDO takes the mark off, REDO puts it back; nothing else of the event
// changes (it stays the rules' own if it was). The tile's key is lit while marked, the block carries the mark.
TEST(MainWindow, GoodMarksTheSelectedEventAndUndoTakesItOff)
{
    tiny::TempDir temp;
    MainWindow window(temp.dir, indexIn(temp));
    window.setSize(1920, 1080);
    window.tabBar().select(tabs::Tab::edit);
    auto rule = tiny::shot(1, 2.0);
    rule.origin = a3t::Origin::prepared;
    window.showTrack(trackWith(temp, {rule}));
    auto& tile = window.eventTile();
    EXPECT_FALSE(tile.goodKey().isEnabled()) << "nothing selected";

    window.nextTile().nextKey().onClick();
    ASSERT_EQ(window.document()->selected(), 0);
    ASSERT_TRUE(tile.goodKey().isEnabled());
    EXPECT_FALSE(tile.goodKey().getToggleState());
    EXPECT_FALSE(window.document()->canUndo());
    tile.goodKey().onClick();
    const auto& marked = window.document()->events()[0];
    EXPECT_TRUE(marked.good);
    EXPECT_EQ(marked.origin, a3t::Origin::prepared) << "still the rules' event: that is what the thumbs-ups measure";
    EXPECT_TRUE(tile.goodKey().getToggleState()) << "lit";
    EXPECT_TRUE(window.strip().markedGood(0));
    EXPECT_TRUE(window.status().contains("good")) << window.status();
    EXPECT_TRUE(window.document()->dirty());

    tile.undoKey().onClick();
    EXPECT_FALSE(window.document()->events()[0].good) << "one undo step";
    EXPECT_FALSE(tile.goodKey().getToggleState());
    EXPECT_FALSE(window.strip().markedGood(0));
    tile.redoKey().onClick();
    EXPECT_TRUE(window.document()->events()[0].good);
    tile.goodKey().onClick();
    EXPECT_FALSE(window.document()->events()[0].good) << "a second press takes the mark off";
}

// T is GOOD's key on the 3D page; it does nothing without a selection and on the other pages.
TEST(MainWindow, TheTKeyTogglesTheThumbsUp)
{
    tiny::TempDir temp;
    MainWindow window(temp.dir, indexIn(temp));
    window.setSize(1920, 1080);
    window.tabBar().select(tabs::Tab::edit);
    window.showTrack(trackWith(temp, {tiny::shot(1, 2.0)}));
    const auto press = [&window] { return window.keyPressedInContent(juce::KeyPress('t', juce::ModifierKeys(), 't')); };
    press();
    EXPECT_FALSE(window.document()->events()[0].good) << "nothing selected: nothing to mark";
    window.nextTile().nextKey().onClick();
    EXPECT_TRUE(press());
    EXPECT_TRUE(window.document()->events()[0].good);
    EXPECT_TRUE(press());
    EXPECT_FALSE(window.document()->events()[0].good);
}

// The mark is on the block as the strip paints it: a bar in the thumbs-up colour along its top edge; an unrated block
// has none.
TEST(MainWindow, AThumbedBlockPaintsTheMark)
{
    tiny::TempDir temp;
    MainWindow window(temp.dir, indexIn(temp));
    window.setSize(1920, 1080);
    window.tabBar().select(tabs::Tab::edit);
    auto liked = tiny::shot(1, 2.0);
    liked.good = true;
    window.showTrack(trackWith(temp, {liked, tiny::shot(2, 2.0)}));
    auto& strip = window.strip();
    ASSERT_TRUE(strip.markedGood(0));
    ASSERT_FALSE(strip.markedGood(1));
    EXPECT_EQ(pixelOfBlockTop(strip, 0), palette::good) << "the marked block's top edge";
    EXPECT_NE(pixelOfBlockTop(strip, 1), palette::good) << "an unrated block has no bar";
}

// Ctrl+S writes the thumbs-up into the file; a reopened file shows it.
TEST(MainWindow, TheThumbsUpIsSavedWithTheEvent)
{
    tiny::TempDir temp;
    MainWindow window(temp.dir, indexIn(temp));
    window.setSize(1920, 1080);
    window.tabBar().select(tabs::Tab::edit);
    tiny::Spec spec;
    spec.events = {tiny::shot(1, 2.0)};
    const auto file = tiny::write(temp.dir, "thumbs", spec);
    window.openFile(file);
    ASSERT_TRUE(uitest::pumpUntil([&] { return window.session().track() != nullptr && !window.session().loading(); }));
    window.nextTile().nextKey().onClick();
    window.eventTile().goodKey().onClick();
    ASSERT_TRUE(window.keyPressedInContent(juce::KeyPress('s', juce::ModifierKeys::commandModifier, 0)));
    const auto reread = a3t::openTrack(file);
    ASSERT_EQ(reread.data.events.size(), 1u);
    EXPECT_TRUE(reread.data.events[0].good);
}

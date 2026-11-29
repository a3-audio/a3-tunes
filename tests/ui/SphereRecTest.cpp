// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "ui/EventDocument.h"
#include "ui/EditorSession.h"
#include "ui/EventPanel.h"
#include "ui/MainWindow.h"
#include "ui/Palette.h"
#include "ui/SphereRec.h"
#include "ui/SphereView.h"
#include "ui/WaveformStrip.h"
#include "MessagePump.h"
#include "TinyA3mkv.h"

#include <gtest/gtest.h>

namespace
{
a3t::Event setpos(int stem, double beat, std::vector<a3t::PathPoint> path = {})
{
    a3t::Event e;
    e.type = a3t::EventType::setpos;
    e.stem = stem;
    e.beat = beat;
    e.path = std::move(path);
    return e;
}

a3t::Event setwidth(int stem, double beat)
{
    a3t::Event e;
    e.type = a3t::EventType::setwidth;
    e.stem = stem;
    e.beat = beat;
    return e;
}

SphereRec::Value direction(double azimuth, double elevation)
{
    SphereRec::Value v;
    v.azimuth = azimuth;
    v.elevation = elevation;
    return v;
}

SphereRec::Value widthOf(double width)
{
    SphereRec::Value v;
    v.width = width;
    return v;
}

constexpr bool playing = true, paused = false;
constexpr auto position = SphereRec::Target::position;
} // namespace

TEST(SphereRec, DragWhilePlayingAddsPathPoints)
{
    EventDocument doc({setpos(0, 4.0)});
    doc.select(0);
    SphereRec rec(doc);
    EXPECT_TRUE(rec.press(position, direction(10.0, 0.0), 5.0, playing, 0));
    rec.move(direction(20.0, 0.0), 5.5);
    rec.move(direction(30.0, 0.0), 6.0);
    rec.tick(6.5); // held still: no new point
    rec.release();

    const auto& event = doc.events()[0];
    EXPECT_EQ(event.azimuth, 0.0) << "the start value stays while playing";
    ASSERT_EQ(event.path.size(), 3u);
    EXPECT_EQ(event.path[0], (a3t::PathPoint{1.0, 10.0, 0.0}));
    EXPECT_EQ(event.path[2], (a3t::PathPoint{2.0, 30.0, 0.0}));
    ASSERT_TRUE(doc.undo());
    EXPECT_TRUE(doc.events()[0].path.empty());
    EXPECT_FALSE(doc.canUndo()) << "one gesture is one undo step";
}

TEST(SphereRec, AHeldBlobKeepsRecordingWhilePlaying)
{
    EventDocument doc({setpos(0, 0.0)});
    doc.select(0);
    SphereRec rec(doc);
    rec.press(position, direction(10.0, 0.0), 1.0, playing, 0);
    for (int i = 1; i <= 8; ++i)
        rec.tick(1.0 + i * 0.25); // held at 10 for two beats
    rec.move(direction(60.0, 0.0), 3.5);
    rec.release();
    EXPECT_NEAR(a3t::poseAt(doc.events(), 0, 2.9, {}).azimuth, 10.0, 1e-6);
}

TEST(SphereRec, DragWhilePausedSetsStartValue)
{
    const std::vector<a3t::PathPoint> path{{1.0, 5.0, 0.0}};
    EventDocument doc({setpos(0, 4.0, path)});
    doc.select(0);
    SphereRec rec(doc);
    EXPECT_TRUE(rec.press(position, direction(40.0, 20.0), 4.0, paused, 0));
    rec.move(direction(50.0, 25.0), 4.0);
    rec.release();

    const auto& event = doc.events()[0];
    EXPECT_EQ(event.azimuth, 50.0);
    EXPECT_EQ(event.elevation, 25.0);
    EXPECT_EQ(event.path, path);
    ASSERT_TRUE(doc.undo());
    EXPECT_EQ(doc.events()[0].azimuth, 0.0);
    EXPECT_FALSE(doc.canUndo());
}

TEST(SphereRec, NoSelectionCreatesSetpos)
{
    EventDocument doc({tiny::shot(1, 0.0)});
    SphereRec rec(doc);
    EXPECT_TRUE(rec.press(position, direction(-30.0, 10.0), 6.2, paused, 2));
    rec.release();

    ASSERT_EQ(doc.events().size(), 2u);
    ASSERT_GE(doc.selected(), 0);
    const auto& event = doc.events()[(size_t)doc.selected()];
    EXPECT_EQ(event.type, a3t::EventType::setpos);
    EXPECT_EQ(event.stem, 2);
    EXPECT_EQ(event.beat, 6.0);
    EXPECT_EQ(event.azimuth, -30.0);
    EXPECT_EQ(event.elevation, 10.0);
    ASSERT_TRUE(doc.undo());
    EXPECT_EQ(doc.events().size(), 1u);
}

TEST(SphereRec, NoSelectionWhilePlayingRecordsIntoTheNewSetpos)
{
    EventDocument doc({});
    SphereRec rec(doc);
    EXPECT_TRUE(rec.press(position, direction(-30.0, 0.0), 6.2, playing, 1));
    rec.move(direction(0.0, 0.0), 7.0);
    rec.release();
    ASSERT_EQ(doc.events().size(), 1u);
    const auto& event = doc.events()[0];
    EXPECT_EQ(event.beat, 6.0) << "on the beat the playhead is in";
    EXPECT_EQ(event.azimuth, -30.0);
    EXPECT_FALSE(event.path.empty());
    ASSERT_TRUE(doc.undo());
    EXPECT_TRUE(doc.events().empty()) << "the new event and its path are one step";
}

TEST(SphereRec, AnotherKindSelectedCreatesSetposOnItsStem)
{
    EventDocument doc({tiny::shot(3, 2.0)});
    doc.select(0);
    SphereRec rec(doc);
    EXPECT_TRUE(rec.press(position, direction(90.0, 0.0), 4.0, paused, 0));
    rec.release();
    ASSERT_EQ(doc.events().size(), 2u);
    EXPECT_EQ(doc.events()[(size_t)doc.selected()].stem, 3);
}

TEST(SphereRec, StopsWithMessageAtLimit)
{
    std::vector<a3t::PathPoint> full;
    for (int i = 1; i < a3t::maxPathPoints; ++i)
        full.push_back({i * 0.25, (i % 2) ? 10.0 : 20.0, 0.0});
    EventDocument doc({setpos(0, 0.0, full)});
    doc.select(0);
    SphereRec rec(doc);
    rec.press(position, direction(40.0, 0.0), 64.0, playing, 0);
    rec.move(direction(50.0, 0.0), 64.5);
    EXPECT_TRUE(rec.notice().contains(juce::String(a3t::maxPathPoints))) << rec.notice();
    rec.release();
    EXPECT_EQ((int)doc.events()[0].path.size(), a3t::maxPathPoints);
}

TEST(SphereRec, WidthDragRecordsTheWidthPath)
{
    EventDocument doc({setwidth(0, 0.0)});
    doc.select(0);
    SphereRec rec(doc);
    EXPECT_TRUE(rec.press(SphereRec::Target::width, widthOf(90.0), 1.0, playing, 0));
    rec.move(widthOf(120.0), 1.5);
    rec.release();
    const auto& path = doc.events()[0].widthPath;
    ASSERT_EQ(path.size(), 2u);
    EXPECT_EQ(path[1], (a3t::WidthPoint{1.5, 120.0}));
}

TEST(SphereRec, WidthWhilePausedWithoutAWidthSetCreatesOne)
{
    EventDocument doc({setpos(0, 0.0)});
    doc.select(0);
    SphereRec rec(doc);
    EXPECT_TRUE(rec.press(SphereRec::Target::width, widthOf(200.0), 2.0, paused, 0));
    rec.release();
    ASSERT_EQ(doc.events().size(), 2u);
    const auto& event = doc.events()[(size_t)doc.selected()];
    EXPECT_EQ(event.type, a3t::EventType::setwidth);
    EXPECT_EQ(event.width, 200.0);
}

TEST(SphereRec, RecOffDoesNotEdit)
{
    SphereView view;
    view.setBounds(0, 0, 400, 440);
    int calls = 0;
    view.onBlob = [&calls](SphereView::Blob, SphereView::Direction) { ++calls; };
    const auto centre = view.sphereArea().getCentre();
    view.dragBlob(SphereView::Blob::down, centre);
    view.dragBlob(SphereView::Blob::move, centre.translated(10.0f, 0.0f));
    view.dragBlob(SphereView::Blob::up, centre.translated(10.0f, 0.0f));
    EXPECT_EQ(calls, 0);

    view.setRecArmed(true);
    view.dragBlob(SphereView::Blob::down, centre);
    view.dragBlob(SphereView::Blob::move, centre.translated(10.0f, 0.0f));
    view.dragBlob(SphereView::Blob::up, centre.translated(10.0f, 0.0f));
    EXPECT_EQ(calls, 3);
}

TEST(SphereRec, TheBlobLandsWhereItIsDrawn)
{
    SphereView view;
    view.setBounds(0, 0, 400, 440);
    view.setPoses({{0.0, 0.0, 60.0}});
    view.setSelectedStem(0);
    for (const auto shown : {SphereView::View::top, SphereView::View::side, SphereView::View::tilt})
    {
        view.setView(shown);
        for (const auto& [azimuth, elevation] : std::vector<std::pair<double, double>>{{30.0, 20.0}, {-120.0, 45.0}})
        {
            if (shown == SphereView::View::side && azimuth > 0.0)
                continue; // a stem straight ahead counts as on the right, the near half
            if (shown == SphereView::View::tilt && std::abs(azimuth) > 90.0)
                continue; // the blob stays on the half the stem is on: the front
            const auto found = view.directionAt(view.pointOf(azimuth, elevation));
            EXPECT_NEAR(found.azimuth, azimuth, 0.5) << (int)shown;
            EXPECT_NEAR(found.elevation, elevation, 0.5) << (int)shown;
        }
    }
}

TEST(SphereRec, PanelRecIsRedWhenArmedAndSnapDefaultsOff)
{
    EventDocument doc({});
    EventPanel panel;
    panel.setDocument(&doc, true);
    panel.setBounds(0, 0, 640, 400);
    EXPECT_FALSE(panel.recArmed());
    EXPECT_FALSE(panel.snapDivision().has_value());

    bool told = false;
    panel.onRecChanged = [&told](bool armed) { told = armed; };
    panel.pressRec();
    EXPECT_TRUE(panel.recArmed());
    EXPECT_TRUE(told);
    const auto image = panel.createComponentSnapshot(panel.getLocalBounds(), false, 1.0f);
    const auto area = panel.recArea();
    ASSERT_FALSE(area.isEmpty());
    const auto colour = image.getPixelAt(area.getX() + 3, area.getCentreY());
    EXPECT_LT(std::abs(colour.getRed() - palette::rec.getRed()) + std::abs(colour.getGreen() - palette::rec.getGreen())
                  + std::abs(colour.getBlue() - palette::rec.getBlue()),
              40)
        << colour.toDisplayString(false).toStdString();

    std::optional<double> snap;
    panel.onSnapChanged = [&snap](std::optional<double> division) { snap = division; };
    panel.chooseSnap(0.5);
    EXPECT_EQ(panel.snapDivision(), std::optional<double>(0.5));
    EXPECT_EQ(snap, std::optional<double>(0.5));
    EXPECT_EQ(EventPanel::snapChoices(), (std::vector<double>{1.0, 0.5, 0.25}));
    panel.chooseSnap(std::nullopt);
    EXPECT_FALSE(panel.snapDivision().has_value());
}

TEST(SphereRec, ArmedWindowDragWithoutSelectionAddsASetpos)
{
    tiny::TempDir temp;
    MainWindow window(temp.dir, temp.dir.getChildFile("state/library.json"));
    window.openFile(tiny::write(temp.dir, "rec", {}));
    ASSERT_TRUE(uitest::pumpUntil([&] { return window.session().track() != nullptr && !window.session().loading(); }));
    ASSERT_NE(window.document(), nullptr);
    ASSERT_TRUE(window.document()->events().empty());

    auto& sphere = window.sphere();
    const auto at = sphere.pointOf(90.0, 0.0);
    sphere.dragBlob(SphereView::Blob::down, at); // REC off: a cursor only
    sphere.dragBlob(SphereView::Blob::up, at);
    EXPECT_TRUE(window.document()->events().empty());

    window.eventPanel().pressRec();
    EXPECT_TRUE(sphere.recArmed());
    sphere.dragBlob(SphereView::Blob::down, at);
    sphere.dragBlob(SphereView::Blob::up, at);
    ASSERT_EQ(window.document()->events().size(), 1u);
    EXPECT_EQ(window.document()->events()[0].type, a3t::EventType::setpos);
    EXPECT_NEAR(window.document()->events()[0].azimuth, 90.0, 1.0);
    EXPECT_EQ(window.document()->selected(), 0);
    EXPECT_EQ(window.strip().selectedEvent(), 0);
}

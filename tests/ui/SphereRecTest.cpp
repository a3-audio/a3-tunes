// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "EventDocument.h"
#include "ui/EditorSession.h"
#include "EventPanel.h"
#include "ui/MainWindow.h"
#include "SphereView.h"
#include "ui/WaveformStrip.h"
#include "MessagePump.h"
#include "TinyA3mkv.h"

#include <gtest/gtest.h>

// SphereRec moved to a3-analysis (plan 11, Task 6.4) with its document tests (tests/SphereRec.cpp
// there); the window's REC wiring stays tested here.
TEST(SphereRec, ArmedWindowDragWithoutSelectionAddsASetpos)
{
    tiny::TempDir temp;
    MainWindow window(temp.dir, temp.dir.getChildFile("state/library.json"));
    window.openFile(tiny::write(temp.dir, "rec", {}));
    ASSERT_TRUE(uitest::pumpUntil([&] { return window.session().track() != nullptr && !window.session().loading(); }));
    ASSERT_NE(window.document(), nullptr);
    ASSERT_TRUE(window.document()->events().empty());

    auto& sphere = window.viewer(SphereView::View::top);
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

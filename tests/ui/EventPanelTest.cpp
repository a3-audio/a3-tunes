// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "ui/EventDocument.h"
#include "ui/EventPanel.h"
#include "ui/Palette.h"
#include "UiTestImages.h"

#include <gtest/gtest.h>

namespace
{
a3t::Event shot(int stem, double beat)
{
    a3t::Event e;
    e.type = a3t::EventType::shot;
    e.stem = stem;
    e.beat = beat;
    e.origin = a3t::Origin::prepared;
    e.seed = 7;
    return e;
}

a3t::Event setpos(int stem, double beat, double azimuth, double elevation)
{
    a3t::Event e;
    e.type = a3t::EventType::setpos;
    e.stem = stem;
    e.beat = beat;
    e.azimuth = azimuth;
    e.elevation = elevation;
    return e;
}

juce::Image paint(EventPanel& panel)
{
    panel.setBounds(0, 0, 560, 330);
    return panel.createComponentSnapshot(panel.getLocalBounds(), false, 1.0f);
}
} // namespace

TEST(EventPanel, DisabledWithoutGridSaysWhy)
{
    EventPanel panel;
    EXPECT_TRUE(panel.reason().contains("track")) << panel.reason();
    EXPECT_FALSE(panel.canAdd());

    EventDocument doc({shot(0, 4.0)});
    doc.select(0);
    panel.setDocument(&doc, false);
    EXPECT_TRUE(panel.reason().contains("grid")) << panel.reason();
    EXPECT_FALSE(panel.canAdd());
    EXPECT_FALSE(panel.canEdit());
    panel.pressAdd(a3t::EventType::setpos);
    panel.enterBeat("12");
    EXPECT_EQ(doc.events().size(), 1u);
    EXPECT_EQ(doc.events()[0].beat, 4.0) << "nothing edits without a grid";

    // The reason is drawn, not only stored.
    const auto image = paint(panel);
    EXPECT_GT(uitest::pixelsUnlike(image, panel.reasonArea(), palette::panel), 30);
}

TEST(EventPanel, WithoutASelectionItSaysHowToGetOne)
{
    EventDocument doc({});
    EventPanel panel;
    panel.setDocument(&doc, true);
    EXPECT_TRUE(panel.reason().isEmpty());
    EXPECT_TRUE(panel.canAdd()) << "adding needs no selection";
    EXPECT_FALSE(panel.canEdit());
    EXPECT_TRUE(panel.shownText(EventPanel::Field::header).contains("No event")) << panel.shownText(EventPanel::Field::header);
}

TEST(EventPanel, ShowsSelectedSetposFields)
{
    auto pos = setpos(1, 8.0, -42.0, 18.0);
    pos.path = {{1.0, -30.0, 18.0}, {2.0, -10.0, 20.0}, {4.0, 10.0, 25.0}};
    EventDocument doc({shot(0, 4.0), pos});
    doc.select(1);
    EventPanel panel;
    panel.setDocument(&doc, true);
    panel.setBeatsPerBar(4);

    EXPECT_TRUE(panel.canEdit());
    const auto header = panel.shownText(EventPanel::Field::header);
    EXPECT_TRUE(header.contains("Stem 2")) << header;
    EXPECT_TRUE(header.contains("Pos set")) << header;
    EXPECT_EQ(panel.shownText(EventPanel::Field::beat), "8");
    EXPECT_EQ(panel.shownText(EventPanel::Field::bar), "bar 3.1");
    EXPECT_EQ(panel.shownText(EventPanel::Field::azimuth), "-42");
    EXPECT_EQ(panel.shownText(EventPanel::Field::elevation), "18");
    EXPECT_EQ(panel.shownText(EventPanel::Field::path), "3 points, 4 beats");
    EXPECT_FALSE(panel.isShown(EventPanel::Field::shape)) << "a setpos has no shape";
    EXPECT_TRUE(panel.isShown(EventPanel::Field::azimuth));

    const auto image = paint(panel);
    EXPECT_GT(uitest::distinctColours(image), 4);
}

TEST(EventPanel, EditingBeatReordersThroughTheDocument)
{
    EventDocument doc({shot(0, 4.0), shot(1, 8.0)});
    doc.select(0);
    EventPanel panel;
    panel.setDocument(&doc, true);
    int edits = 0;
    panel.onEdited = [&edits] { ++edits; };

    panel.enterBeat("12");
    ASSERT_EQ(doc.events().size(), 2u);
    EXPECT_EQ(doc.events()[1].beat, 12.0);
    EXPECT_EQ(doc.events()[1].stem, 0);
    EXPECT_EQ(doc.selected(), 1) << "the edited event stays selected";
    EXPECT_EQ(doc.events()[1].origin, a3t::Origin::hand) << "an edit makes it a hand event, as in StemDeck";
    EXPECT_TRUE(doc.canUndo());
    EXPECT_EQ(edits, 1);
    EXPECT_EQ(panel.shownText(EventPanel::Field::beat), "12");

    panel.nudge(-4.0); // one bar back, as StemDeck's nudge keys
    EXPECT_EQ(doc.events()[doc.selected()].beat, 8.0);
}

TEST(EventPanel, ARefusedEditIsShownAndChangesNothing)
{
    EventDocument doc({shot(0, 4.0), shot(0, 8.0)});
    doc.select(0);
    EventPanel panel;
    panel.setDocument(&doc, true);
    const auto before = doc.events();

    panel.enterBeat("8"); // stem 1 already has a shot on beat 8
    EXPECT_EQ(doc.events(), before);
    EXPECT_FALSE(panel.notice().isEmpty());
    EXPECT_EQ(panel.shownText(EventPanel::Field::beat), "4") << "the field shows the event again";

    panel.enterBeat("soon");
    EXPECT_EQ(doc.events(), before);
    EXPECT_FALSE(panel.notice().isEmpty());
}

TEST(EventPanel, AddSetposAtPlayhead)
{
    auto pos = setpos(2, 0.0, 90.0, 10.0);
    EventDocument doc({pos});
    doc.select(0);
    EventPanel panel;
    panel.setDocument(&doc, true);
    panel.setPlayheadBeat(9.4);

    panel.pressAdd(a3t::EventType::setpos);
    ASSERT_EQ(doc.events().size(), 2u);
    const auto& added = doc.events()[(size_t)doc.selected()];
    EXPECT_EQ(added.type, a3t::EventType::setpos);
    EXPECT_EQ(added.stem, 2) << "on the shown stem";
    EXPECT_EQ(added.beat, 9.0) << "on the nearest beat, as StemDeck places an event while it stands";
    EXPECT_EQ(added.azimuth, 90.0) << "starting where the stem is at that beat";
    EXPECT_EQ(added.elevation, 10.0);
    EXPECT_EQ(added.origin, a3t::Origin::hand);

    panel.setPlayheadBeat(-0.6);
    panel.pressAdd(a3t::EventType::shot);
    EXPECT_EQ(doc.events()[(size_t)doc.selected()].beat, 0.0) << "never before the first beat";
    EXPECT_EQ(doc.events()[(size_t)doc.selected()].type, a3t::EventType::shot);
}

TEST(EventPanel, AddWithoutSelectionUsesTheChosenStem)
{
    EventDocument doc({});
    EventPanel panel;
    panel.setDocument(&doc, true);
    panel.setPlayheadBeat(4.0);
    panel.chooseStem(3);
    panel.pressAdd(a3t::EventType::setwidth);
    ASSERT_EQ(doc.events().size(), 1u);
    EXPECT_EQ(doc.events()[0].stem, 3);
    EXPECT_EQ(doc.events()[0].width, a3t::defaultWidthDegrees);
}

TEST(EventPanel, ShotFieldsEditThroughTheDocument)
{
    EventDocument doc({shot(1, 4.0)});
    doc.select(0);
    EventPanel panel;
    panel.setDocument(&doc, true);
    ASSERT_TRUE(panel.isShown(EventPanel::Field::shape));
    EXPECT_EQ(panel.shownText(EventPanel::Field::origin), "prepared");
    const auto event = [&doc] { return doc.events()[(size_t)doc.selected()]; };

    panel.chooseShape(a3t::Shape::ping);
    EXPECT_EQ(event().shape, a3t::Shape::ping);
    EXPECT_EQ(panel.shownText(EventPanel::Field::shape), "CROSS") << "ping is the pad CROSS";
    EXPECT_EQ(panel.shownText(EventPanel::Field::origin), "hand");

    panel.pressShotKey(stemevents::ShotKey::longer);
    EXPECT_EQ(event().bars, 8.0);
    panel.pressShotKey(stemevents::ShotKey::longer);
    EXPECT_EQ(event().bars, 8.0) << "clamped as StemDeck's key";
    panel.chooseBars(0.25);
    EXPECT_EQ(event().bars, 0.25);

    panel.pressShotKey(stemevents::ShotKey::faster);
    EXPECT_EQ(event().speed, 2.0);
    panel.chooseSpeed(0.5);
    EXPECT_EQ(event().speed, 0.5);

    panel.pressShotKey(stemevents::ShotKey::reverse);
    EXPECT_TRUE(event().reversed);
    panel.pressShotKey(stemevents::ShotKey::forward);
    EXPECT_FALSE(event().reversed);

    const auto seed = event().seed;
    panel.pressNewSeed();
    EXPECT_NE(event().seed, seed);

    panel.setActive(false);
    EXPECT_FALSE(event().active);

    int steps = 0;
    while (doc.undo())
        ++steps;
    EXPECT_EQ(steps, 9) << "every edit is one undo step; a clamped key is none";
    EXPECT_EQ(doc.events()[0], shot(1, 4.0));
}

TEST(EventPanel, LengthAndTempoChoicesAreStemDecksSets)
{
    EXPECT_EQ(EventPanel::lengthChoices(), (std::vector<double>{0.25, 0.5, 1.0, 2.0, 4.0, 8.0}));
    EXPECT_EQ(EventPanel::speedChoices(), (std::vector<double>{0.25, 0.5, 1.0, 2.0, 4.0}));
}

TEST(EventPanel, SetposAndWidthFieldsEditAndDeletePath)
{
    auto pos = setpos(0, 4.0, 0.0, 0.0);
    pos.path = {{1.0, 20.0, 0.0}};
    a3t::Event width;
    width.type = a3t::EventType::setwidth;
    width.stem = 1;
    width.beat = 4.0;
    width.widthPath = {{2.0, 90.0}};
    EventDocument doc({pos, width});
    EventPanel panel;
    panel.setDocument(&doc, true);

    doc.select(0);
    panel.refresh();
    panel.enterAzimuth("190"); // wraps, as StemDeck's home does
    EXPECT_EQ(doc.events()[0].azimuth, -170.0);
    panel.enterElevation("120");
    EXPECT_EQ(doc.events()[0].elevation, 90.0);
    panel.pressDeletePath();
    EXPECT_TRUE(doc.events()[0].path.empty());

    doc.select(1);
    panel.refresh();
    EXPECT_EQ(panel.shownText(EventPanel::Field::path), "1 point, 2 beats");
    panel.enterWidth("400");
    EXPECT_EQ(doc.events()[1].width, 360.0);
    panel.pressDeletePath();
    EXPECT_TRUE(doc.events()[1].widthPath.empty());
    EXPECT_EQ(panel.shownText(EventPanel::Field::path), "none");

    panel.pressDeleteEvent();
    EXPECT_EQ(doc.events().size(), 1u);
    EXPECT_EQ(doc.selected(), -1);
    EXPECT_TRUE(doc.undo());
    EXPECT_EQ(doc.events().size(), 2u);
}

TEST(EventPanel, UndoAndRedoKeys)
{
    EventDocument doc({shot(0, 4.0)});
    doc.select(0);
    EventPanel panel;
    panel.setDocument(&doc, true);
    panel.enterBeat("6");
    panel.pressUndo();
    EXPECT_EQ(doc.events()[0].beat, 4.0);
    EXPECT_EQ(panel.shownText(EventPanel::Field::beat), "4");
    panel.pressRedo();
    EXPECT_EQ(doc.events()[0].beat, 6.0);
}

// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "ui/EventDocument.h"

#include <gtest/gtest.h>

#include <limits>

namespace
{
a3t::Event shot(int stem, double beat)
{
    a3t::Event e;
    e.type = a3t::EventType::shot;
    e.stem = stem;
    e.beat = beat;
    return e;
}

a3t::Event setpos(int stem, double beat, double azimuth = 0.0, double elevation = 0.0)
{
    a3t::Event e;
    e.type = a3t::EventType::setpos;
    e.stem = stem;
    e.beat = beat;
    e.azimuth = azimuth;
    e.elevation = elevation;
    return e;
}

a3t::Event setwidth(int stem, double beat, double width)
{
    a3t::Event e;
    e.type = a3t::EventType::setwidth;
    e.stem = stem;
    e.beat = beat;
    e.width = width;
    return e;
}

std::vector<double> beatsOf(const EventDocument& doc)
{
    std::vector<double> beats;
    for (const auto& e : doc.events())
        beats.push_back(e.beat);
    return beats;
}
} // namespace

TEST(EventDocument, InsertKeepsOrder)
{
    EventDocument doc({shot(0, 4.0), shot(0, 12.0)});
    const auto edit = doc.insertEvent(shot(1, 8.0));
    ASSERT_TRUE(edit.ok()) << edit.error;
    EXPECT_EQ(edit.index, 1);
    EXPECT_EQ(beatsOf(doc), (std::vector<double>{4.0, 8.0, 12.0}));

    // Same beat and stem: the position event sorts before the shot, as a3t's EventList does.
    const auto pos = doc.insertEvent(setpos(1, 8.0, 30.0));
    ASSERT_TRUE(pos.ok()) << pos.error;
    EXPECT_EQ(pos.index, 1);
    EXPECT_EQ(doc.events()[1].type, a3t::EventType::setpos);
    EXPECT_EQ(doc.events()[2].type, a3t::EventType::shot);
}

TEST(EventDocument, InsertRefusesAnOccupiedSlot)
{
    EventDocument doc({shot(0, 4.0)});
    const auto edit = doc.insertEvent(shot(0, 4.0));
    EXPECT_FALSE(edit.ok());
    EXPECT_EQ(doc.events().size(), 1u);
    EXPECT_FALSE(doc.dirty());
}

TEST(EventDocument, ReplaceRefusesWidthOver360)
{
    EventDocument doc({setwidth(2, 4.0, 60.0)});
    const auto before = doc.events();
    EXPECT_FALSE(doc.replaceEvent(0, setwidth(2, 4.0, 361.0)).ok());
    EXPECT_FALSE(doc.replaceEvent(0, setwidth(2, 4.0, std::numeric_limits<double>::quiet_NaN())).ok());
    auto withPath = setwidth(2, 4.0, 60.0);
    withPath.widthPath = {{1.0, 400.0}};
    EXPECT_FALSE(doc.replaceEvent(0, withPath).ok());
    EXPECT_EQ(doc.events(), before);
    EXPECT_FALSE(doc.dirty());
    EXPECT_TRUE(doc.replaceEvent(0, setwidth(2, 4.0, 360.0)).ok());
}

TEST(EventDocument, ReplaceRefusesPathBeyondLimits)
{
    EventDocument doc({setpos(0, 0.0)});
    const auto before = doc.events();

    auto tooMany = setpos(0, 0.0);
    for (int i = 1; i <= a3t::maxPathPoints + 1; ++i)
        tooMany.path.push_back({(double)i, 0.0, 0.0});
    EXPECT_FALSE(doc.replaceEvent(0, tooMany).ok());

    auto tooLong = setpos(0, 0.0);
    tooLong.path = {{1.0, 0.0, 0.0}, {a3t::maxPathBeats + 1.0, 10.0, 0.0}};
    EXPECT_FALSE(doc.replaceEvent(0, tooLong).ok());

    auto notIncreasing = setpos(0, 0.0);
    notIncreasing.path = {{2.0, 0.0, 0.0}, {2.0, 10.0, 0.0}};
    EXPECT_FALSE(doc.replaceEvent(0, notIncreasing).ok());

    EXPECT_EQ(doc.events(), before);

    auto fits = setpos(0, 0.0);
    for (int i = 1; i <= a3t::maxPathPoints; ++i)
        fits.path.push_back({(double)i, 0.0, 0.0});
    EXPECT_TRUE(doc.replaceEvent(0, fits).ok());
}

TEST(EventDocument, RefusesWhatStemDeckRefuses)
{
    EventDocument doc({shot(0, 0.0)});
    auto badBars = shot(0, 0.0);
    badBars.bars = 3.0; // not one of 1/4, 1/2, 1, 2, 4, 8
    EXPECT_FALSE(doc.replaceEvent(0, badBars).ok());
    auto badSpeed = shot(0, 0.0);
    badSpeed.speed = 3.0;
    EXPECT_FALSE(doc.replaceEvent(0, badSpeed).ok());
    EXPECT_FALSE(doc.replaceEvent(0, shot(4, 0.0)).ok()) << "a deck has four stems";
    EXPECT_FALSE(doc.replaceEvent(0, shot(0, std::numeric_limits<double>::infinity())).ok());
    EXPECT_FALSE(doc.replaceEvent(0, setpos(0, 0.0, 0.0, 91.0)).ok());
    EXPECT_FALSE(doc.replaceEvent(5, shot(0, 1.0)).ok()) << "no such event";
}

TEST(EventDocument, ReplaceMovesTheEventAndItsSelection)
{
    EventDocument doc({shot(0, 4.0), shot(1, 8.0), shot(2, 12.0)});
    doc.select(0);
    const auto edit = doc.replaceEvent(0, shot(0, 16.0));
    ASSERT_TRUE(edit.ok()) << edit.error;
    EXPECT_EQ(edit.index, 2);
    EXPECT_EQ(doc.selected(), 2);
    EXPECT_EQ(beatsOf(doc), (std::vector<double>{8.0, 12.0, 16.0}));
}

TEST(EventDocument, EraseSelectedClearsSelection)
{
    EventDocument doc({shot(0, 4.0), shot(1, 8.0), shot(2, 12.0)});
    EXPECT_EQ(doc.select(1), 1);
    ASSERT_TRUE(doc.eraseEvent(1).ok());
    EXPECT_EQ(doc.selected(), -1);
    EXPECT_EQ(beatsOf(doc), (std::vector<double>{4.0, 12.0}));

    // Erasing an earlier event keeps the same event selected.
    doc.select(1);
    ASSERT_TRUE(doc.eraseEvent(0).ok());
    EXPECT_EQ(doc.selected(), 0);
    EXPECT_EQ(doc.events()[0].beat, 12.0);

    EXPECT_EQ(doc.select(7), -1) << "out of range selects nothing";
    EXPECT_FALSE(doc.eraseEvent(3).ok());
}

TEST(EventDocument, DirtyAfterChangeCleanAfterMarkSaved)
{
    EventDocument doc({shot(0, 4.0)});
    EXPECT_FALSE(doc.dirty());
    doc.select(0);
    EXPECT_FALSE(doc.dirty()) << "selecting is no edit";
    ASSERT_TRUE(doc.insertEvent(shot(1, 4.0)).ok());
    EXPECT_TRUE(doc.dirty());
    doc.markSaved();
    EXPECT_FALSE(doc.dirty());
}

TEST(EventDocument, AnEmptyDocumentSelectsNothing)
{
    EventDocument doc({});
    EXPECT_EQ(doc.select(0), -1);
    EXPECT_EQ(doc.selected(), -1);
    EXPECT_FALSE(doc.eraseEvent(0).ok());
}

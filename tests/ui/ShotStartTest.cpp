// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
// A shot's start position (EDIT's 2 START POSITION, decided 2026-12-17) is the stem's setpos at the shot's beat. MOVE
// takes it along with the shot (shotstart::follow).
#include "ui/ShotStart.h"

#include "TinyA3mkv.h"

#include <gtest/gtest.h>

namespace
{
a3t::Event positionAt(int stem, double beat, double azimuth)
{
    a3t::Event e;
    e.type = a3t::EventType::setpos;
    e.stem = stem;
    e.beat = beat;
    e.azimuth = azimuth;
    return e;
}

const a3t::Event* setposAt(const EventDocument& document, int stem, double beat)
{
    const auto at = document.indexAt(stem, beat, a3t::EventType::setpos);
    if (at < 0 || document.events()[(size_t)at].type != a3t::EventType::setpos)
        return nullptr;
    return &document.events()[(size_t)at];
}

const a3t::Event& shotAt(const EventDocument& document, int stem, double beat)
{
    return document.events()[(size_t)document.indexAt(stem, beat, a3t::EventType::shot)];
}
} // namespace

TEST(ShotStart, ThePositionAtTheShotsBeatIsItsStart)
{
    EventDocument document({positionAt(0, 2.0, 45.0), tiny::shot(0, 2.0), positionAt(1, 2.0, 10.0)});
    const auto* start = shotstart::startOf(document, shotAt(document, 0, 2.0));
    ASSERT_NE(start, nullptr);
    EXPECT_DOUBLE_EQ(start->azimuth, 45.0);
    EventDocument without({tiny::shot(0, 2.0), positionAt(0, 3.0, 45.0), positionAt(1, 2.0, 10.0)});
    EXPECT_EQ(shotstart::startOf(without, shotAt(without, 0, 2.0)), nullptr) << "another beat or stem is not its";
}

TEST(ShotStart, TheStartFollowsAMoveAndNothingElseDoes)
{
    EventDocument document(
        {positionAt(0, 2.0, 45.0), tiny::shot(0, 2.0), positionAt(1, 2.0, 10.0), positionAt(0, 3.0, 90.0)});
    const auto before = shotAt(document, 0, 2.0);
    ASSERT_TRUE(document.nudge(document.indexAt(0, 2.0), 4.0).ok());
    const auto after = shotAt(document, 0, 6.0);
    ASSERT_EQ(shotstart::follow(document, before, after), "");
    EXPECT_EQ(setposAt(document, 0, 2.0), nullptr) << "gone from the old beat";
    ASSERT_NE(setposAt(document, 0, 6.0), nullptr);
    EXPECT_DOUBLE_EQ(setposAt(document, 0, 6.0)->azimuth, 45.0);
    EXPECT_EQ(setposAt(document, 0, 6.0)->origin, a3t::Origin::hand);
    ASSERT_NE(setposAt(document, 1, 2.0), nullptr) << "another stem's position stays";
    ASSERT_NE(setposAt(document, 0, 3.0), nullptr) << "a position on another beat stays";
    EXPECT_EQ(document.events().size(), 4u);
}

TEST(ShotStart, ALengthChangeLeavesTheStart)
{
    EventDocument document({positionAt(0, 2.0, 45.0), tiny::shot(0, 2.0)});
    const auto before = shotAt(document, 0, 2.0);
    auto after = before;
    after.bars = 2.0;
    ASSERT_TRUE(document.replaceEvent(document.indexAt(0, 2.0), after).ok());
    ASSERT_EQ(shotstart::follow(document, before, after), "");
    EXPECT_NE(setposAt(document, 0, 2.0), nullptr);
}

// A position already on the target beat is another one's: it stays, the start stays behind, and the caller is told.
TEST(ShotStart, APositionOnTheTargetBeatIsNotOverwritten)
{
    EventDocument document({positionAt(0, 2.0, 45.0), tiny::shot(0, 2.0), positionAt(0, 6.0, 90.0)});
    const auto before = shotAt(document, 0, 2.0);
    ASSERT_TRUE(document.nudge(document.indexAt(0, 2.0), 4.0).ok());
    EXPECT_NE(shotstart::follow(document, before, shotAt(document, 0, 6.0)), "");
    EXPECT_DOUBLE_EQ(setposAt(document, 0, 6.0)->azimuth, 90.0);
    EXPECT_DOUBLE_EQ(setposAt(document, 0, 2.0)->azimuth, 45.0);
}

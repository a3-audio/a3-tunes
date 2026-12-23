// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "ui/VolumeTile.h"

#include <gtest/gtest.h>

#include <vector>

namespace
{
using Rect = juce::Rectangle<float>;

// Today's tiles at 1366 and 1440 px, the next layout's, and one at 1920 px.
const std::vector<Rect> areas{{0, 14, 62, 206}, {3, 17, 68, 277}, {0, 26, 80, 224}, {200, 20, 92, 320}};

Rect mirrored(Rect r, Rect area) { return r.withX(area.getX() + area.getRight() - r.getRight()); }
} // namespace

TEST(VolumeTile, DeckAsMeterIsOutsideAndItsFaderInside)
{
    for (const auto& area : areas)
    {
        const auto t = volumeTile(area, true);
        EXPECT_LT(t.meter.getRight(), t.numbers.getX());
        EXPECT_LE(t.numbers.getRight(), t.cap.getX()) << area.getWidth();
        EXPECT_NEAR(t.slot.getCentreX(), t.cap.getCentreX(), 1.0f);
        EXPECT_GT(t.ticks.getX(), t.slot.getRight()) << "the ticks away from the meter's numbers";
        EXPECT_NEAR(t.lamp.getX(), t.meter.getX(), 0.01f) << "the lamp on top of the meter";
        EXPECT_NEAR(t.lamp.getWidth(), t.meter.getWidth(), 0.01f);
        EXPECT_LT(t.lamp.getBottom(), t.meter.getY());
    }
}

TEST(VolumeTile, DeckBIsDeckAMirrored)
{
    for (const auto& area : areas)
    {
        const auto a = volumeTile(area, true), b = volumeTile(area, false);
        for (const auto part : {&VolumeTile::fader, &VolumeTile::slot, &VolumeTile::cap, &VolumeTile::ticks,
                                &VolumeTile::lamp, &VolumeTile::meter, &VolumeTile::numbers, &VolumeTile::numberTicks})
            EXPECT_EQ(b.*part, mirrored(a.*part, area)) << area.getWidth();
        EXPECT_TRUE(a.meterLeft);
        EXPECT_FALSE(b.meterLeft);
    }
}

TEST(VolumeTile, NothingOverlapsAndAllStaysInTheTile)
{
    for (const auto& area : areas)
    {
        const auto t = volumeTile(area, true);
        const Rect parts[] = {t.lamp, t.meter, t.numberTicks, t.numbers, t.cap};
        for (const auto& a : parts)
        {
            EXPECT_FALSE(a.isEmpty()) << area.getWidth();
            EXPECT_TRUE(area.contains(a)) << area.getWidth() << ": " << a.toString();
            for (const auto& b : parts)
                if (&a != &b)
                    EXPECT_FALSE(a.intersects(b)) << a.toString() << " / " << b.toString();
        }
        EXPECT_TRUE(area.contains(t.ticks));
        EXPECT_TRUE(area.contains(t.slot));
    }
}

// The cap is half as wide as it was; what the hand can grab is not.
TEST(VolumeTile, TheFaderIsAsWideAsTheTile)
{
    for (const auto& area : areas)
    {
        const auto t = volumeTile(area, true);
        EXPECT_EQ(t.fader.getX(), area.getX());
        EXPECT_EQ(t.fader.getWidth(), area.getWidth());
        EXPECT_EQ(t.fader.getY(), t.slot.getY());
        EXPECT_EQ(t.fader.getBottom(), t.slot.getBottom());
    }
}

// The ticks mark where the cap's line can stand: from the top of its travel to the bottom.
TEST(VolumeTile, TheTicksSpanTheTravelOfTheCapsLine)
{
    for (const auto& area : areas)
    {
        const auto t = volumeTile(area, true);
        EXPECT_NEAR(t.ticks.getY(), t.cap.getCentreY(), 0.01f);
        EXPECT_NEAR(t.ticks.getBottom(), t.slot.getBottom() - t.cap.getHeight() * 0.5f, 0.01f);
        EXPECT_EQ((int)t.cap.getHeight(), faderCapHeight(area.getWidth()));
        EXPECT_EQ(faderCapHeight(area.getWidth()) % 2, 0);
    }
}

TEST(VolumeTile, TheNumbersAreReadableInTheNarrowestTile)
{
    for (const auto& area : areas)
        EXPECT_GE(volumeTile(area, true).letters, 8.0f) << area.getWidth();
}

// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
// EDIT's 7 WIDTH tile between 6 ELEVATION and 8 NEXT (2026-12-18): one pot gives the selected shot a width of its own, a
// setwidth at its start and a resetwidth at its end, after which the stem falls back to its lane's live width. The
// pair (widthpair) follows the shot.
#include "ui/EditPage.h"
#include "ui/WidthPair.h"
#include "ui/WidthTile.h"

#include "TinyA3mkv.h"

#include <gtest/gtest.h>

namespace
{
constexpr int perBar = 4;

a3t::Event widthEvent(a3t::EventType type, int stem, double beat, double degrees = a3t::defaultWidthDegrees)
{
    a3t::Event e;
    e.type = type;
    e.stem = stem;
    e.beat = beat;
    e.width = degrees;
    return e;
}

// The events of `stem` of the width kind, as (type, beat, width).
struct Seen
{
    a3t::EventType type;
    double beat, width;
    bool operator==(const Seen& o) const { return type == o.type && beat == o.beat && width == o.width; }
};

std::ostream& operator<<(std::ostream& out, const Seen& s)
{
    return out << (s.type == a3t::EventType::setwidth ? "set " : "reset ") << s.beat << " " << s.width;
}

std::vector<Seen> widthsOf(const EventDocument& document, int stem = 0)
{
    std::vector<Seen> out;
    for (const auto& e : document.events())
        if (e.stem == stem && (e.type == a3t::EventType::setwidth || e.type == a3t::EventType::resetwidth))
            out.push_back({e.type, e.beat, e.type == a3t::EventType::setwidth ? e.width : 0.0});
    return out;
}

Seen set(double beat, double width)
{
    return {a3t::EventType::setwidth, beat, width};
}

Seen reset(double beat)
{
    return {a3t::EventType::resetwidth, beat, 0.0};
}

const a3t::Event& shotAt(const EventDocument& document, int stem, double beat)
{
    return document.events()[(size_t)document.indexAt(stem, beat, a3t::EventType::shot)];
}
} // namespace

// A 4-bar shot at beat 2 ends at beat 18: its width is a setwidth at 2 and a resetwidth at 18; a second turn edits the
// one there, no second pair.
TEST(WidthPair, TheShotsWidthIsASetAtItsStartAndAResetAtItsEnd)
{
    EventDocument document({tiny::shot(0, 2.0)});
    const auto shot = shotAt(document, 0, 2.0);
    EXPECT_EQ(widthpair::widthOf(document, shot), nullptr) << "none yet: the lane's";
    ASSERT_EQ(widthpair::set(document, shot, 90.0, perBar), "");
    EXPECT_EQ(widthsOf(document), (std::vector<Seen>{set(2.0, 90.0), reset(18.0)}));
    ASSERT_NE(widthpair::widthOf(document, shot), nullptr);
    EXPECT_DOUBLE_EQ(widthpair::widthOf(document, shot)->width, 90.0);
    ASSERT_EQ(widthpair::set(document, shot, 120.0, perBar), "");
    EXPECT_EQ(widthsOf(document), (std::vector<Seen>{set(2.0, 120.0), reset(18.0)}));
}

TEST(WidthPair, ClearTakesBothOut)
{
    EventDocument document({tiny::shot(0, 2.0)});
    const auto shot = shotAt(document, 0, 2.0);
    ASSERT_EQ(widthpair::set(document, shot, 90.0, perBar), "");
    widthpair::clear(document, shot, perBar);
    EXPECT_TRUE(widthsOf(document).empty());
    EXPECT_EQ(document.events().size(), 1u) << "the shot stays";
}

// The next event's setwidth on the end beat holds that slot: its width follows the shot directly, no reset between.
TEST(WidthPair, NoResetWhereTheNextWidthStarts)
{
    EventDocument document({tiny::shot(0, 2.0), widthEvent(a3t::EventType::setwidth, 0, 18.0, 200.0)});
    const auto shot = shotAt(document, 0, 2.0);
    ASSERT_EQ(widthpair::set(document, shot, 90.0, perBar), "");
    EXPECT_EQ(widthsOf(document), (std::vector<Seen>{set(2.0, 90.0), set(18.0, 200.0)}));
    widthpair::clear(document, shot, perBar);
    EXPECT_EQ(widthsOf(document), (std::vector<Seen>{set(18.0, 200.0)})) << "the next one's width is not touched";
}

// Back to back: the second shot's width replaces the first one's reset at its start; when it goes, the first one's
// reset comes back there.
TEST(WidthPair, BackToBackShotsShareTheSlotBetweenThem)
{
    EventDocument document({tiny::shot(0, 2.0), tiny::shot(0, 18.0)});
    ASSERT_EQ(widthpair::set(document, shotAt(document, 0, 2.0), 90.0, perBar), "");
    ASSERT_EQ(widthpair::set(document, shotAt(document, 0, 18.0), 30.0, perBar), "");
    EXPECT_EQ(widthsOf(document), (std::vector<Seen>{set(2.0, 90.0), set(18.0, 30.0), reset(34.0)}));
    widthpair::clear(document, shotAt(document, 0, 18.0), perBar);
    EXPECT_EQ(widthsOf(document), (std::vector<Seen>{set(2.0, 90.0), reset(18.0)}));
}

TEST(WidthPair, TheResetFollowsALengthChange)
{
    EventDocument document({tiny::shot(0, 2.0)});
    const auto before = shotAt(document, 0, 2.0);
    ASSERT_EQ(widthpair::set(document, before, 90.0, perBar), "");
    auto after = before;
    after.bars = 2.0;
    ASSERT_TRUE(document.replaceEvent(document.indexAt(0, 2.0), after).ok());
    ASSERT_EQ(widthpair::follow(document, before, after, perBar), "");
    EXPECT_EQ(widthsOf(document), (std::vector<Seen>{set(2.0, 90.0), reset(10.0)}));
}

TEST(WidthPair, ThePairFollowsAMove)
{
    EventDocument document({tiny::shot(0, 2.0)});
    const auto before = shotAt(document, 0, 2.0);
    ASSERT_EQ(widthpair::set(document, before, 90.0, perBar), "");
    ASSERT_TRUE(document.nudge(document.indexAt(0, 2.0), 4.0).ok());
    const auto after = shotAt(document, 0, 6.0);
    ASSERT_EQ(widthpair::follow(document, before, after, perBar), "");
    EXPECT_EQ(widthsOf(document), (std::vector<Seen>{set(6.0, 90.0), reset(22.0)}));
}

TEST(WidthPair, AShotWithoutAWidthMovesAlone)
{
    EventDocument document({tiny::shot(0, 2.0), widthEvent(a3t::EventType::setwidth, 0, 4.0, 200.0)});
    const auto before = shotAt(document, 0, 2.0);
    ASSERT_TRUE(document.nudge(document.indexAt(0, 2.0), 4.0).ok());
    ASSERT_EQ(widthpair::follow(document, before, shotAt(document, 0, 6.0), perBar), "");
    EXPECT_EQ(widthsOf(document), (std::vector<Seen>{set(4.0, 200.0)})) << "a lone width of a file stays as it was";
}

TEST(WidthPair, ACopyGetsTheOriginalsWidth)
{
    EventDocument document({tiny::shot(0, 2.0)});
    const auto original = shotAt(document, 0, 2.0);
    ASSERT_EQ(widthpair::set(document, original, 90.0, perBar), "");
    auto duplicate = original;
    duplicate.beat = 18.0;
    ASSERT_TRUE(document.insertEvent(duplicate).ok());
    ASSERT_EQ(widthpair::copy(document, original, duplicate, perBar), "");
    EXPECT_EQ(widthsOf(document), (std::vector<Seen>{set(2.0, 90.0), set(18.0, 90.0), reset(34.0)}));
}

// ---- the tile ---------------------------------------------------------------------------------------------------

TEST(WidthTile, ItsPotSpansTheWidthsOfTheLanesPots)
{
    WidthTile tile;
    EXPECT_DOUBLE_EQ(tile.pot().getMinimum(), a3t::minWidthDegrees);
    EXPECT_DOUBLE_EQ(tile.pot().getMaximum(), a3t::maxWidthDegrees);
    EXPECT_DOUBLE_EQ(tile.pot().getInterval(), 1.0);
}

TEST(WidthTile, ATurnSaysTheWidthADoubleTapTheLane)
{
    WidthTile tile;
    WidthTile::Shown shown;
    shown.enabled = true;
    tile.show(shown);
    std::vector<double> widths;
    int lanes = 0;
    tile.onWidth = [&](double degrees) { widths.push_back(degrees); };
    tile.onLane = [&] { ++lanes; };
    tile.pot().setValue(90.0, juce::sendNotificationSync);
    EXPECT_EQ(widths, (std::vector<double>{90.0}));
    tile.pot().onDoubleTap();
    EXPECT_EQ(lanes, 1);
}

TEST(WidthTile, ShowsTheShotsWidthOrTheLanes)
{
    WidthTile tile;
    WidthTile::Shown shown;
    shown.degrees = 90.0;
    shown.own = true;
    shown.enabled = true;
    tile.show(shown);
    EXPECT_EQ(tile.valueText(), juce::String::fromUTF8("90\xc2\xb0"));
    EXPECT_DOUBLE_EQ(tile.pot().getValue(), 90.0);
    shown.own = false;
    shown.degrees = 75.0;
    tile.show(shown);
    EXPECT_EQ(tile.valueText(), juce::String::fromUTF8("LANE 75\xc2\xb0"));
    EXPECT_DOUBLE_EQ(tile.pot().getValue(), 75.0);
    shown.enabled = false;
    tile.show(shown);
    EXPECT_FALSE(tile.pot().isEnabled()) << "no shot selected: nothing to give a width";
}

// Relative layout: at the laptop's and the mockup's size the pot and the value lie in the body, the widest value fits
// its label on one line, the name fits the head.
TEST(WidthTile, ItsTextFitsAtEverySize)
{
    for (const auto size : {juce::Point<int>{1366, 680}, juce::Point<int>{1920, 990}})
    {
        const auto l = editpage::layoutFor(juce::Rectangle<int>(0, 0, size.x, size.y), 26);
        WidthTile tile;
        tile.setBounds(l.tile(editpage::Tile::width).withZeroOrigin());
        tile.setKeys(l.keys);
        const auto body = editpage::tileBody(tile.getLocalBounds(), l.keys);
        const auto pot = tile.pot().getBounds(), value = tile.valueArea();
        ASSERT_FALSE(pot.isEmpty()) << size.x;
        ASSERT_FALSE(value.isEmpty()) << size.x;
        EXPECT_TRUE(body.contains(pot)) << size.x;
        EXPECT_TRUE(body.contains(value)) << size.x;
        EXPECT_FALSE(pot.intersects(value)) << size.x;
        EXPECT_LE(value.getBottom(), editpage::tileFoot(tile.getLocalBounds(), l.keys).getY()) << "over the foot";
        EXPECT_GE(pot.getWidth(), l.keys.height) << "a pot at least a key high, " << size.x;
        EXPECT_LE(juce::GlyphArrangement::getStringWidth(tile.valueFont(), WidthTile::widestValue()),
                  (float)value.getWidth())
            << WidthTile::widestValue() << " at " << size.x;
        EXPECT_GE(tile.valueFont().getHeight(), editpage::keyFont(l.keys, {}, 1 << 20).getHeight() * 0.8f)
            << "the value is not squeezed below a key's letters, " << size.x;
    }
}

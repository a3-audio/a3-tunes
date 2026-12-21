// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
// The workflow row's 1 EVENT and 8 NEXT after the feedback of 2026-12-18: tile 1 knows one kind of event (no type row)
// and holds what was the move bar (the selected event's title, MOVE, UNDO, REDO); tile 8's keys are one size.
#include "ui/EditPage.h"
#include "ui/EventTile.h"
#include "ui/NextTile.h"
#include "ui/WidthTile.h"

#include <gtest/gtest.h>

#include <limits>

namespace
{
constexpr int line = 26;

editpage::Layout layoutAt(int width, int height)
{
    return editpage::layoutFor(juce::Rectangle<int>(0, 0, width, height), line);
}

std::vector<juce::TextButton*> keysOf(juce::Component& tile)
{
    std::vector<juce::TextButton*> out;
    for (auto* child : tile.getChildren())
        if (auto* key = dynamic_cast<juce::TextButton*>(child))
            out.push_back(key);
    return out;
}

using Move = EventTile::Move;

EventTile::Shown shownWith(bool canAdd, bool canEdit, bool canUndo, bool canRedo)
{
    EventTile::Shown shown;
    shown.canAdd = canAdd;
    shown.canEdit = canEdit;
    shown.canUndo = canUndo;
    shown.canRedo = canRedo;
    return shown;
}
constexpr Move allMoves[] = {Move::barBack, Move::barForward, Move::beatBack, Move::beatForward};
} // namespace

// "1 der eventtyp ist quatsch, schmeiß den raus": no SHOT | POS | WIDTH row; + NEW, DUPLICATE, DELETE stay.
TEST(EventTile, HasNoTypeRow)
{
    EventTile tile;
    for (auto* key : keysOf(tile))
        for (const auto* word : {"SHOT", "POS", "WIDTH"})
            EXPECT_NE(key->getButtonText(), word) << "no type key left";
    EXPECT_EQ(tile.newKey().getParentComponent(), &tile);
    EXPECT_EQ(tile.duplicateKey().getParentComponent(), &tile);
    EXPECT_EQ(tile.deleteKey().getParentComponent(), &tile);
    int added = 0;
    tile.onNew = [&added] { ++added; };
    tile.show(shownWith(true, false, false, false));
    tile.newKey().onClick();
    EXPECT_EQ(added, 1) << "+ NEW asks for one (a shot), no type with it";
}

// The move bar is dissolved into tile 1: MOVE, UNDO and REDO are its keys and do what they did.
TEST(EventTile, HoldsMoveUndoAndRedo)
{
    EventTile tile;
    for (auto move : allMoves)
        EXPECT_EQ(tile.moveKey(move).getParentComponent(), &tile);
    EXPECT_EQ(tile.undoKey().getParentComponent(), &tile);
    EXPECT_EQ(tile.redoKey().getParentComponent(), &tile);
    EXPECT_EQ(keysOf(tile).size(), 11u) << "+ NEW, GOOD, DELETE, DUPLICATE, INVERTED, four MOVE keys, UNDO, REDO";

    std::vector<Move> moved;
    int undone = 0, redone = 0;
    tile.onMove = [&moved](Move m) { moved.push_back(m); };
    tile.onUndo = [&undone] { ++undone; };
    tile.onRedo = [&redone] { ++redone; };
    for (auto move : allMoves)
        tile.moveKey(move).onClick();
    tile.undoKey().onClick();
    tile.redoKey().onClick();
    EXPECT_EQ(moved, std::vector<Move>(std::begin(allMoves), std::end(allMoves)));
    EXPECT_EQ(undone, 1);
    EXPECT_EQ(redone, 1);
}

// As in the move bar: MOVE with an event to edit, UNDO and REDO when there is a step to take.
TEST(EventTile, KeysAreEnabledAsTheMoveBarsWere)
{
    EventTile tile;
    for (auto move : allMoves)
        EXPECT_FALSE(tile.moveKey(move).isEnabled()) << "nothing shown: nothing to move";
    EXPECT_FALSE(tile.undoKey().isEnabled());
    EXPECT_FALSE(tile.redoKey().isEnabled());
    EXPECT_EQ(tile.statusText(), EventTile::nothingSelected);

    auto selected = shownWith(true, true, true, false);
    selected.status = juce::String::fromUTF8("Stem 3 \xc2\xb7 Shot \xc2\xb7 bar 34.1");
    selected.stem = juce::Colours::red;
    tile.show(selected);
    for (auto move : allMoves)
        EXPECT_TRUE(tile.moveKey(move).isEnabled());
    EXPECT_TRUE(tile.undoKey().isEnabled());
    EXPECT_FALSE(tile.redoKey().isEnabled());
    EXPECT_TRUE(tile.statusText().startsWith("Stem 3"));

    tile.show(shownWith(true, false, false, true));
    for (auto move : allMoves)
        EXPECT_FALSE(tile.moveKey(move).isEnabled());
    EXPECT_FALSE(tile.duplicateKey().isEnabled());
    EXPECT_TRUE(tile.redoKey().isEnabled());
    EXPECT_EQ(tile.statusText(), EventTile::nothingSelected);
}

// Every key lies in the tile's body, none on another; the title in the head, + NEW first under it.
TEST(EventTile, ItsKeysFitTheTileAtEverySize)
{
    for (const auto size : {juce::Point<int>{1366, 680}, juce::Point<int>{1440, 800}, juce::Point<int>{1920, 990}})
    {
        const auto l = layoutAt(size.x, size.y);
        EventTile tile;
        tile.setBounds(l.tile(editpage::Tile::event).withZeroOrigin());
        tile.setKeys(l.keys);
        const auto body = editpage::tileBody(tile.getLocalBounds(), l.keys);
        const auto keys = keysOf(tile);
        for (size_t i = 0; i < keys.size(); ++i)
        {
            const auto r = keys[i]->getBounds();
            ASSERT_FALSE(r.isEmpty()) << keys[i]->getButtonText() << " at " << size.x;
            EXPECT_TRUE(body.contains(r)) << keys[i]->getButtonText() << " at " << size.x;
            EXPECT_GE(r.getHeight(), l.keys.height) << "a whole key high: " << keys[i]->getButtonText();
            for (size_t j = i + 1; j < keys.size(); ++j)
                EXPECT_FALSE(r.intersects(keys[j]->getBounds()))
                    << keys[i]->getButtonText() << " on " << keys[j]->getButtonText() << " at " << size.x;
        }
        EXPECT_LE(tile.statusArea().getBottom(), body.getY()) << "the title is the tile's heading";
        EXPECT_GT(tile.statusArea().getWidth(), tile.getWidth() / 2);
        for (auto* key : keys)
            EXPECT_GE(key->getY(), tile.newKey().getY()) << "+ NEW first";
        EXPECT_EQ(tile.moveKey(Move::barBack).getY(), tile.moveKey(Move::barForward).getY()) << "BAR in one row";
        EXPECT_EQ(tile.moveKey(Move::beatBack).getY(), tile.moveKey(Move::beatForward).getY()) << "BEAT in one row";
        EXPECT_LT(tile.moveKey(Move::barBack).getRight(), tile.moveKey(Move::barForward).getX()) << "back at the left";
        EXPECT_EQ(tile.undoKey().getY(), tile.redoKey().getY());
        EXPECT_GT(tile.undoKey().getY(), tile.moveKey(Move::beatBack).getY()) << "UNDO REDO last";
    }
}

// Tile 1's paired keys were about 55 px wide at 1366 and DUPLICATE shrank every key's letters (2026-12-18): the tile is
// wide enough that every word fits its key at the keys' own letter size, and all its keys share that one size.
TEST(EventTile, EveryWordFitsItsKeyAtTheKeysOwnLetterSize)
{
    for (const auto size : {juce::Point<int>{1366, 768}, juce::Point<int>{1920, 1080}})
    {
        const auto l = layoutAt(size.x, size.y);
        EventTile tile;
        tile.setBounds(l.tile(editpage::Tile::event).withZeroOrigin());
        tile.setKeys(l.keys);
        const auto own = editpage::keyFont(l.keys, {}, std::numeric_limits<int>::max()).getHeight();
        for (auto* key : keysOf(tile))
        {
            const auto text = key->getButtonText();
            EXPECT_FLOAT_EQ(editpage::keyFont(l.keys, text, key->getWidth()).getHeight(), own)
                << text << " fits its key unshrunk at " << size.x << "x" << size.y << " (" << key->getWidth() << " wide)";
            EXPECT_FLOAT_EQ(key->getLookAndFeel().getTextButtonFont(*key, key->getHeight()).getHeight(), own)
                << text << ": one letter size for every key, " << size.x;
        }
    }
}

// DUPLICATE INVERTED (2026-12-18): INVERTED beside DUPLICATE, + NEW beside DELETE above them; only a shot runs back.
TEST(EventTile, InvertedSitsBesideDuplicate)
{
    const auto l = layoutAt(1366, 768);
    EventTile tile;
    tile.setBounds(l.tile(editpage::Tile::event).withZeroOrigin());
    tile.setKeys(l.keys);
    EXPECT_EQ(tile.invertedKey().getButtonText(), "INVERTED");
    EXPECT_EQ(tile.invertedKey().getY(), tile.duplicateKey().getY()) << "DUPLICATE | INVERTED in one row";
    EXPECT_LT(tile.duplicateKey().getRight(), tile.invertedKey().getX());
    EXPECT_NEAR(tile.invertedKey().getWidth(), tile.duplicateKey().getWidth(), 1) << "a pair: one key's width each";
    EXPECT_EQ(tile.deleteKey().getY(), tile.newKey().getY()) << "+ NEW | DELETE above";
    EXPECT_LT(tile.newKey().getY(), tile.duplicateKey().getY());

    int inverted = 0;
    tile.onDuplicateInverted = [&inverted] { ++inverted; };
    auto shown = shownWith(true, true, false, false);
    tile.show(shown);
    EXPECT_FALSE(tile.invertedKey().isEnabled()) << "not a shot";
    shown.canInvert = true;
    tile.show(shown);
    ASSERT_TRUE(tile.invertedKey().isEnabled());
    tile.invertedKey().onClick();
    EXPECT_EQ(inverted, 1);
}

// The thumbs-up (2026-12-21): GOOD sits in the first row between + NEW and DELETE, on the selected event, lit while the
// event carries the mark.
TEST(EventTile, GoodSitsInTheFirstRowAndStaysLitWhileTheEventIsMarked)
{
    for (const auto size : {juce::Point<int>{1366, 768}, juce::Point<int>{1920, 1080}})
    {
        const auto l = layoutAt(size.x, size.y);
        EventTile tile;
        tile.setBounds(l.tile(editpage::Tile::event).withZeroOrigin());
        tile.setKeys(l.keys);
        EXPECT_EQ(tile.goodKey().getButtonText(), "GOOD");
        EXPECT_EQ(tile.goodKey().getY(), tile.newKey().getY()) << "in the first row";
        EXPECT_EQ(tile.goodKey().getY(), tile.deleteKey().getY());
        EXPECT_LT(tile.newKey().getRight(), tile.goodKey().getX()) << "+ NEW | GOOD | DELETE";
        EXPECT_LT(tile.goodKey().getRight(), tile.deleteKey().getX());
        EXPECT_NEAR(tile.goodKey().getWidth(), tile.newKey().getWidth(), 1) << "three keys of one width";
    }
    EventTile tile;
    int pressed = 0;
    tile.onGood = [&pressed] { ++pressed; };
    tile.show(shownWith(true, false, false, false));
    EXPECT_FALSE(tile.goodKey().isEnabled()) << "nothing to mark";
    auto shown = shownWith(true, true, false, false);
    tile.show(shown);
    ASSERT_TRUE(tile.goodKey().isEnabled());
    EXPECT_FALSE(tile.goodKey().getToggleState());
    tile.goodKey().onClick();
    EXPECT_EQ(pressed, 1);
    shown.good = true;
    tile.show(shown);
    EXPECT_TRUE(tile.goodKey().getToggleState()) << "lit while marked";
}

TEST(EventTile, NamesEveryKindOfEvent)
{
    EXPECT_EQ(EventTile::kindWord(a3t::EventType::shot), "Shot");
    EXPECT_EQ(EventTile::kindWord(a3t::EventType::setpos), "Position");
    EXPECT_EQ(EventTile::kindWord(a3t::EventType::setwidth), "Width");
    EXPECT_EQ(EventTile::kindWord(a3t::EventType::resetpos), "Position reset");
    EXPECT_EQ(EventTile::kindWord(a3t::EventType::resetwidth), "Width reset");
    EXPECT_EQ(EventTile::kindWord(a3t::EventType::unknown), "Event");
}

// The badges count the tiles as the maintainer reads the row (2026-12-18): 1, 2, 3, 4, 6, then WIDTH 7 and NEXT 8.
TEST(WorkflowBadges, WidthIsSevenAndNextIsEight)
{
    EXPECT_STREQ(WidthTile::badge, "7");
    EXPECT_STREQ(NextTile::badge, "8");
}

// "7 buttons gleichgroß": NEXT and PREV one size.
TEST(NextTile, NextAndPrevAreOneSize)
{
    for (const auto size : {juce::Point<int>{1366, 680}, juce::Point<int>{1440, 800}, juce::Point<int>{1920, 990}})
    {
        const auto l = layoutAt(size.x, size.y);
        NextTile tile;
        tile.setBounds(l.tile(editpage::Tile::next).withZeroOrigin());
        tile.setKeys(l.keys);
        const auto next = tile.nextKey().getBounds(), prev = tile.prevKey().getBounds();
        ASSERT_FALSE(next.isEmpty());
        EXPECT_EQ(next.getWidth(), prev.getWidth()) << size.x;
        EXPECT_EQ(next.getHeight(), prev.getHeight()) << size.x;
        EXPECT_LT(next.getBottom(), prev.getY()) << "NEXT over PREV";
        const auto body = editpage::tileBody(tile.getLocalBounds(), l.keys);
        EXPECT_TRUE(body.contains(next));
        EXPECT_TRUE(body.contains(prev));
        EXPECT_LE(prev.getBottom(), editpage::tileFoot(tile.getLocalBounds(), l.keys).getY()) << "over the foot line";
    }
}

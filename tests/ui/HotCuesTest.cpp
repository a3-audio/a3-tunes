// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "ui/HotCues.h"
#include "CueRoles.h"

#include <gtest/gtest.h>

namespace
{
a3t::Cue cue(a3t::Cue::Kind kind, int slot, double time, const juce::String& colour = {}, const juce::String& name = {})
{
    a3t::Cue c;
    c.kind = kind;
    c.slot = slot;
    c.time = time;
    c.colour = colour;
    c.name = name;
    return c;
}
} // namespace

TEST(HotCues, StartsEmptyWithEightPadsLetteredAToH)
{
    HotCues hot;
    EXPECT_EQ(HotCues::pads, 8);
    for (int pad = 0; pad < HotCues::pads; ++pad)
        EXPECT_FALSE(hot.isSet(pad));
    EXPECT_EQ(HotCues::letter(0), "A");
    EXPECT_EQ(HotCues::letter(7), "H");
    EXPECT_FALSE(hot.dirty());
    EXPECT_FALSE(hot.deleteArmed());
}

TEST(HotCues, LoadsHotSlotsZeroToSevenAndNothingElse)
{
    HotCues hot({cue(a3t::Cue::Kind::hot, 0, 1.5, "#112233"), cue(a3t::Cue::Kind::hot, 7, 9.0),
                 cue(a3t::Cue::Kind::hot, 8, 20.0), cue(a3t::Cue::Kind::memory, 0, 30.0),
                 cue(a3t::Cue::Kind::load, 1, 40.0)});
    EXPECT_TRUE(hot.isSet(0));
    EXPECT_TRUE(hot.isSet(7));
    EXPECT_FALSE(hot.isSet(1));
    EXPECT_DOUBLE_EQ(hot.timeOf(0), 1.5);
    EXPECT_DOUBLE_EQ(hot.timeOf(7), 9.0);
    EXPECT_FALSE(hot.dirty()) << "loading is not an edit";
}

TEST(HotCues, AnEmptyPadSetsAtThePlayheadAndReportsIt)
{
    HotCues hot;
    const auto press = hot.press(2, 12.25, 200.0);
    EXPECT_EQ(press.action, HotCues::Action::set);
    EXPECT_DOUBLE_EQ(press.seconds, 12.25);
    EXPECT_TRUE(hot.isSet(2));
    EXPECT_DOUBLE_EQ(hot.timeOf(2), 12.25);
    EXPECT_TRUE(hot.dirty());
    EXPECT_EQ(hot.colourOf(2), HotCues::defaultColour()) << "a new cue is green";
}

TEST(HotCues, ASetPadJumpsToItsCueAndDoesNotMoveIt)
{
    HotCues hot({cue(a3t::Cue::Kind::hot, 3, 40.0)});
    const auto press = hot.press(3, 99.0, 200.0);
    EXPECT_EQ(press.action, HotCues::Action::jump);
    EXPECT_DOUBLE_EQ(press.seconds, 40.0);
    EXPECT_DOUBLE_EQ(hot.timeOf(3), 40.0);
    EXPECT_FALSE(hot.dirty()) << "a jump changes nothing";
}

TEST(HotCues, ACueAtZeroIsASetCue)
{
    HotCues hot;
    EXPECT_EQ(hot.press(0, 0.0, 200.0).action, HotCues::Action::set);
    EXPECT_TRUE(hot.isSet(0));
    EXPECT_EQ(hot.press(0, 50.0, 200.0).action, HotCues::Action::jump);
}

TEST(HotCues, ACueBeyondTheEndIsHeldInsideTheTrack)
{
    HotCues hot;
    EXPECT_LT(hot.press(0, 250.0, 200.0).seconds, 200.0);
    EXPECT_DOUBLE_EQ(HotCues().press(1, -3.0, 200.0).seconds, 0.0);
    EXPECT_DOUBLE_EQ(HotCues().press(1, 5.0, 0.0).seconds, 0.0) << "a track of no length";
}

TEST(HotCues, DeleteIsAToggleAndTheNextSetPadIsRemoved)
{
    HotCues hot({cue(a3t::Cue::Kind::hot, 1, 10.0), cue(a3t::Cue::Kind::hot, 2, 20.0)});
    hot.setDeleteArmed(true);
    EXPECT_TRUE(hot.deleteArmed());
    const auto press = hot.press(1, 5.0, 200.0);
    EXPECT_EQ(press.action, HotCues::Action::deleted);
    EXPECT_FALSE(hot.isSet(1));
    EXPECT_TRUE(hot.isSet(2));
    EXPECT_FALSE(hot.deleteArmed()) << "as CALL/DELETE then the pad: one pad per press of DELETE";
    EXPECT_TRUE(hot.dirty());
    EXPECT_EQ(hot.press(2, 5.0, 200.0).action, HotCues::Action::jump) << "back to normal";
}

TEST(HotCues, DeleteOnAnEmptyPadDoesNothingAndStaysArmed)
{
    HotCues hot;
    hot.setDeleteArmed(true);
    EXPECT_EQ(hot.press(4, 5.0, 200.0).action, HotCues::Action::none);
    EXPECT_FALSE(hot.isSet(4)) << "armed, an empty pad does not set";
    EXPECT_TRUE(hot.deleteArmed());
    EXPECT_FALSE(hot.dirty());
}

TEST(HotCues, TheToggleFlipsAndAnOutOfRangePadIsRefused)
{
    HotCues hot;
    hot.toggleDelete();
    EXPECT_TRUE(hot.deleteArmed());
    hot.toggleDelete();
    EXPECT_FALSE(hot.deleteArmed());
    EXPECT_EQ(hot.press(8, 5.0, 200.0).action, HotCues::Action::none);
    EXPECT_EQ(hot.press(-1, 5.0, 200.0).action, HotCues::Action::none);
}

TEST(HotCues, ColourIsPerPadAndFallsBackToGreen)
{
    HotCues hot({cue(a3t::Cue::Kind::hot, 0, 1.0, "#ff0000"), cue(a3t::Cue::Kind::hot, 1, 2.0, "not a colour"),
                 cue(a3t::Cue::Kind::hot, 2, 3.0, "")});
    EXPECT_EQ(hot.colourOf(0), juce::Colour(0xffff0000));
    EXPECT_EQ(hot.colourOf(1), HotCues::defaultColour());
    EXPECT_EQ(hot.colourOf(2), HotCues::defaultColour());
    EXPECT_EQ(hot.colourTextOf(0), "#ff0000") << "the file's own text is kept";
}

TEST(HotCues, ParsesAndWritesColourText)
{
    EXPECT_EQ(HotCues::parseColour("#28e214"), juce::Colour(0xff28e214));
    EXPECT_EQ(HotCues::parseColour("28E214"), juce::Colour(0xff28e214));
    EXPECT_EQ(HotCues::parseColour("#8028e214"), juce::Colour(0x8028e214));
    EXPECT_FALSE(HotCues::parseColour("#28e21").has_value());
    EXPECT_FALSE(HotCues::parseColour("").has_value());
    EXPECT_FALSE(HotCues::parseColour("#gg0000").has_value());
    EXPECT_EQ(HotCues::colourText(juce::Colour(0xff28e214)), "#28e214");
}

TEST(HotCues, SaveKeepsEveryOtherCueAndItsPlace)
{
    const std::vector<a3t::Cue> file{cue(a3t::Cue::Kind::memory, 0, 5.0, "", "mem"), cue(a3t::Cue::Kind::hot, 1, 10.0),
                                     cue(a3t::Cue::Kind::hot, 12, 50.0, "#abcdef", "late"),
                                     cue(a3t::Cue::Kind::load, 2, 0.5), cue(a3t::Cue::Kind::hot, 4, 20.0)};
    HotCues hot(file);
    hot.press(0, 3.0, 100.0);   // new, slot 0
    hot.setDeleteArmed(true);
    hot.press(1, 0.0, 100.0);   // slot 1 gone
    const auto merged = hot.mergedInto(file);

    ASSERT_EQ(merged.size(), 5u);
    EXPECT_TRUE(hotcues::same(merged[0], file[0])) << "memory cue in its place";
    EXPECT_TRUE(hotcues::same(merged[1], file[2])) << "slot 12 untouched, where the deleted pad was";
    EXPECT_TRUE(hotcues::same(merged[2], file[3]));
    EXPECT_TRUE(hotcues::same(merged[3], file[4])) << "slot 4 as it was";
    EXPECT_EQ(merged[4].kind, a3t::Cue::Kind::hot);
    EXPECT_EQ(merged[4].slot, 0);
    EXPECT_DOUBLE_EQ(merged[4].time, 3.0);
    EXPECT_EQ(merged[4].colour, "") << "a new pad cue has no colour of its own: its name gives it one";
}

TEST(HotCues, AnUnchangedPadKeepsItsFileFieldsIncludingUnknownKeys)
{
    auto original = cue(a3t::Cue::Kind::hot, 5, 33.0, "#010203", "drop");
    auto* extra = new juce::DynamicObject();
    extra->setProperty("future", 7);
    original.extra = juce::var(extra);
    HotCues hot({original});
    hot.press(0, 1.0, 100.0);
    const auto merged = hot.mergedInto({original});
    ASSERT_EQ(merged.size(), 2u);
    EXPECT_TRUE(hotcues::same(merged[0], original));
}

TEST(HotCues, MarkSavedClearsTheDirtyFlagAndShowsTheSavedCues)
{
    HotCues hot;
    hot.press(0, 1.0, 100.0);
    EXPECT_TRUE(hot.dirty());
    hot.markSaved();
    EXPECT_FALSE(hot.dirty());
    EXPECT_TRUE(hot.isSet(0));
}

TEST(HotCues, QuantisesToTheNearestBeatOrLeavesTheTimeAlone)
{
    // 120 BPM from 0.1 s: beats every 0.5 s at 0.1, 0.6, 1.1 ...
    EXPECT_NEAR(hotcues::cueTime(1.0, {120.0, 0.1}, true), 1.1, 1e-9);
    EXPECT_NEAR(hotcues::cueTime(0.8, {120.0, 0.1}, true), 0.6, 1e-9);
    EXPECT_NEAR(hotcues::cueTime(1.0, {120.0, 0.1}, false), 1.0, 1e-9) << "QUANTIZE off";
    EXPECT_NEAR(hotcues::cueTime(1.0, {0.0, 0.0}, true), 1.0, 1e-9) << "no grid: unquantised";
    EXPECT_NEAR(hotcues::cueTime(0.02, {120.0, 0.4}, true), 0.0, 1e-9) << "never before the track";
}

// The cue colour concept (CueRoles.h): a cue's own colour first, else its role's by its name, else green.
TEST(HotCues, ACueWithoutAColourOfItsOwnTakesItsRolesColourByName)
{
    using cueroles::Role;
    HotCues hot({cue(a3t::Cue::Kind::hot, 0, 1.0, "", "INTRO"), cue(a3t::Cue::Kind::hot, 1, 2.0, "", "DROP"),
                 cue(a3t::Cue::Kind::hot, 2, 3.0, "", "BREAK"), cue(a3t::Cue::Kind::hot, 3, 4.0, "", "vocal in"),
                 cue(a3t::Cue::Kind::hot, 4, 5.0, "#ff00ff", "DROP")});
    EXPECT_EQ(hot.colourOf(0), juce::Colour(cueroles::colourOf(Role::intro)));
    EXPECT_EQ(hot.colourOf(1), juce::Colour(cueroles::colourOf(Role::drop)));
    EXPECT_EQ(hot.colourOf(2), juce::Colour(cueroles::colourOf(Role::breakdown)));
    EXPECT_EQ(hot.colourOf(3), HotCues::defaultColour()) << "a name of the DJ's own: the manual green";
    EXPECT_EQ(hot.colourOf(4), juce::Colour(0xffff00ff)) << "a colour the user set stays";
}

TEST(HotCues, APadCueNamedLaterTakesItsRolesColour)
{
    HotCues hot;
    hot.press(5, 10.0, 200.0);
    EXPECT_EQ(hot.colourTextOf(5), "") << "no colour of its own";
    EXPECT_EQ(hot.colourOf(5), HotCues::defaultColour());
    hot.setName(5, "BREAK");
    EXPECT_EQ(hot.colourOf(5), juce::Colour(cueroles::colourOf(cueroles::Role::breakdown)));
    hot.setColour(5, juce::Colour(0xff00ffff));
    EXPECT_EQ(hot.colourOf(5), juce::Colour(0xff00ffff)) << "the CUE page's choice wins";
}

TEST(HotCues, TheDefaultIsTheManualRolesGreen)
{
    EXPECT_EQ(HotCues::defaultColour(), juce::Colour(cueroles::colourOf(cueroles::Role::manual)));
    EXPECT_EQ(HotCues::defaultColour(), juce::Colour(0xff28e214));
}

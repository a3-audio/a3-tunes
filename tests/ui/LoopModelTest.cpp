// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
// Loops slice 1: the pure loop model of a deck (LIVE's IN / OUT / LOOP, the pads' loops) and how a pad press
// works with it (cueloops::press).
#include "ui/HotCues.h"
#include "ui/LoopModel.h"

#include <gtest/gtest.h>

namespace
{
a3t::Loop loop(int slot, double in, double out, const juce::String& name = {}, bool active = false)
{
    a3t::Loop l;
    l.slot = slot;
    l.in = in;
    l.out = out;
    l.name = name;
    l.active = active;
    return l;
}

a3t::Cue hot(int slot, double time, const juce::String& name = {})
{
    a3t::Cue c;
    c.kind = a3t::Cue::Kind::hot;
    c.slot = slot;
    c.time = time;
    c.name = name;
    return c;
}

const hotcues::Grid grid120{120.0, 0.5}; // a beat every 0.5 s from 0.5 s
const hotcues::Grid noGrid{};
constexpr double length = 60.0;
} // namespace

TEST(LoopModel, LoadsPadLoopsZeroToSevenOnly)
{
    LoopModel loops({loop(0, 1.0, 3.0), loop(7, 10.0, 12.0), loop(8, 20.0, 22.0), loop(-1, 30.0, 31.0)});
    EXPECT_TRUE(loops.hasLoop(0));
    EXPECT_TRUE(loops.hasLoop(7));
    EXPECT_FALSE(loops.hasLoop(1));
    EXPECT_FALSE(loops.hasLoop(8)) << "slot 8 is not a pad";
    EXPECT_DOUBLE_EQ(loops.rangeOf(0)->in, 1.0);
    EXPECT_DOUBLE_EQ(loops.rangeOf(0)->out, 3.0);
    EXPECT_FALSE(loops.running());
    EXPECT_FALSE(loops.dirty());
}

TEST(LoopModel, InThenOutStartsAMemoryLoopThatIsNotSaved)
{
    LoopModel loops;
    EXPECT_EQ(loops.markOut(2.0, noGrid, false, length), LoopModel::Out::noIn);
    loops.markIn(1.0);
    ASSERT_TRUE(loops.markedIn().has_value());
    EXPECT_EQ(loops.markOut(3.0, noGrid, false, length), LoopModel::Out::started);
    EXPECT_TRUE(loops.running());
    EXPECT_EQ(loops.currentPad(), -1) << "a memory loop: no pad";
    EXPECT_DOUBLE_EQ(loops.current()->in, 1.0);
    EXPECT_DOUBLE_EQ(loops.current()->out, 3.0);
    EXPECT_FALSE(loops.markedIn().has_value()) << "OUT ends the marking";
    EXPECT_FALSE(loops.dirty()) << "an unassigned loop is not saved";
    EXPECT_TRUE(loops.mergedInto({}, HotCues()).empty());
}

TEST(LoopModel, OutBeforeInIsRefusedAndATooShortOneIsLengthenedToTheMinimum)
{
    LoopModel loops;
    loops.markIn(2.0);
    EXPECT_EQ(loops.markOut(1.5, grid120, false, length), LoopModel::Out::tooShort);
    EXPECT_FALSE(loops.running());
    EXPECT_TRUE(loops.markedIn().has_value()) << "IN stays marked";
    EXPECT_EQ(loops.markOut(2.01, grid120, false, length), LoopModel::Out::started);
    EXPECT_NEAR(loops.current()->length(), LoopModel::minBeats * 0.5, 1e-9) << "a 1/16 at 120 BPM";
    LoopModel gridless;
    gridless.markIn(2.0);
    EXPECT_EQ(gridless.markOut(2.001, noGrid, false, length), LoopModel::Out::started);
    EXPECT_NEAR(gridless.current()->length(), LoopModel::minSeconds, 1e-9);
}

TEST(LoopModel, QuantisedOutLandsOnABeatAndOnTheSameBeatMakesOneBeat)
{
    LoopModel loops;
    loops.markIn(1.0);
    EXPECT_EQ(loops.markOut(2.9, grid120, true, length), LoopModel::Out::started);
    EXPECT_DOUBLE_EQ(loops.current()->out, 3.0);
    LoopModel soon;
    soon.markIn(1.0);
    EXPECT_EQ(soon.markOut(1.1, grid120, true, length), LoopModel::Out::started);
    EXPECT_DOUBLE_EQ(soon.current()->out, 1.5) << "the same beat: one beat long";
}

TEST(LoopModel, OutIsHeldInsideTheTrack)
{
    LoopModel loops;
    loops.markIn(59.0);
    EXPECT_EQ(loops.markOut(70.0, noGrid, false, length), LoopModel::Out::started);
    EXPECT_LE(loops.current()->out, length);
}

TEST(LoopModel, LoopEndsARunningLoopAndReloopsAStoredOne)
{
    LoopModel loops;
    EXPECT_EQ(loops.toggle(), LoopModel::Toggle::none) << "no loop yet";
    loops.markIn(1.0);
    loops.markOut(3.0, noGrid, false, length);
    EXPECT_EQ(loops.toggle(), LoopModel::Toggle::ended);
    EXPECT_FALSE(loops.running());
    ASSERT_TRUE(loops.current().has_value()) << "kept for the reloop";
    EXPECT_EQ(loops.toggle(), LoopModel::Toggle::started) << "reloop: back to its start";
    EXPECT_TRUE(loops.running());
}

TEST(LoopModel, APadLoopStartsAndARunningLoopIsStoredOnAnEmptyPad)
{
    LoopModel loops({loop(2, 4.0, 6.0)});
    EXPECT_FALSE(loops.startPad(1));
    ASSERT_TRUE(loops.startPad(2));
    EXPECT_TRUE(loops.running());
    EXPECT_EQ(loops.currentPad(), 2);

    LoopModel live;
    live.markIn(1.0);
    live.markOut(2.0, noGrid, false, length);
    EXPECT_TRUE(live.assignCurrentToPad(5));
    EXPECT_TRUE(live.hasLoop(5));
    EXPECT_EQ(live.currentPad(), 5);
    EXPECT_TRUE(live.dirty());
    EXPECT_FALSE(live.assignCurrentToPad(5)) << "a pad with a loop is not overwritten";
}

TEST(LoopModel, MoveCurrentKeepsTheLengthAndLeavesThePadAsSaved)
{
    LoopModel loops({loop(2, 4.0, 6.0)});
    EXPECT_FALSE(loops.moveCurrent(1.0, length)) << "none runs";
    loops.startPad(2);
    ASSERT_TRUE(loops.moveCurrent(8.0, length));
    EXPECT_DOUBLE_EQ(loops.current()->in, 12.0);
    EXPECT_DOUBLE_EQ(loops.current()->out, 14.0);
    EXPECT_TRUE(loops.running());
    EXPECT_EQ(loops.currentPad(), -1);
    EXPECT_DOUBLE_EQ(loops.rangeOf(2)->in, 4.0);
    EXPECT_FALSE(loops.dirty()) << "nothing to save";
    EXPECT_FALSE(loops.moveCurrent(-12.5, length)) << "before the start";
    EXPECT_FALSE(loops.moveCurrent(length - 13.0, length)) << "past the end";
    EXPECT_DOUBLE_EQ(loops.current()->in, 12.0) << "refused: as it was";
    loops.toggle();
    EXPECT_FALSE(loops.moveCurrent(1.0, length)) << "ended: it stays for the reloop";
}

TEST(LoopModel, StartBeatsMakesALoopOfThatLengthOnTheGrid)
{
    LoopModel loops;
    loops.markIn(3.0);
    ASSERT_TRUE(loops.startBeats(10.0, 4.0, grid120, length));
    EXPECT_DOUBLE_EQ(loops.current()->in, 10.0);
    EXPECT_DOUBLE_EQ(loops.current()->out, 12.0);
    EXPECT_TRUE(loops.running());
    EXPECT_EQ(loops.currentPad(), -1);
    EXPECT_FALSE(loops.markedIn()) << "a mark from before is gone";
    EXPECT_FALSE(loops.dirty());
    EXPECT_NEAR(*loops.runningBeats(grid120), 4.0, 1e-9);
    EXPECT_FALSE(loops.runningBeats(noGrid));
    EXPECT_FALSE(loops.startBeats(59.0, 4.0, grid120, length)) << "past the end";
    EXPECT_FALSE(loops.startBeats(20.0, 4.0, noGrid, length));
    EXPECT_DOUBLE_EQ(loops.current()->in, 10.0) << "refused: as it was";
    EXPECT_TRUE(loops.startBeats(58.0, 4.0, grid120, length)) << "to the very end";
    loops.toggle();
    EXPECT_FALSE(loops.runningBeats(grid120)) << "ended";
}

TEST(LoopModel, ScaleCurrentGoesFromItsInAndStopsAtAQuarterBeat)
{
    LoopModel loops;
    EXPECT_EQ(loops.scaleCurrent(0.5, grid120, length), LoopModel::Resize::none);
    loops.startBeats(10.0, 4.0, grid120, length);
    for (const auto beats : {2.0, 1.0, 0.5, 0.25})
    {
        EXPECT_EQ(loops.scaleCurrent(0.5, grid120, length), LoopModel::Resize::done);
        EXPECT_DOUBLE_EQ(loops.current()->in, 10.0);
        EXPECT_NEAR(*loops.runningBeats(grid120), beats, 1e-9);
    }
    EXPECT_EQ(loops.scaleCurrent(0.5, grid120, length), LoopModel::Resize::tooShort);
    EXPECT_NEAR(*loops.runningBeats(grid120), 0.25, 1e-9) << "refused: as it was";
    EXPECT_EQ(loops.scaleCurrent(2.0, grid120, length), LoopModel::Resize::done);
    EXPECT_NEAR(*loops.runningBeats(grid120), 0.5, 1e-9);
    loops.toggle();
    EXPECT_EQ(loops.scaleCurrent(2.0, grid120, length), LoopModel::Resize::none) << "ended: it stays for the reloop";
}

TEST(LoopModel, ScalingPastTheEndIsRefusedNotCut)
{
    LoopModel loops;
    loops.startBeats(57.0, 4.0, grid120, length);
    EXPECT_EQ(loops.scaleCurrent(2.0, grid120, length), LoopModel::Resize::pastEnd);
    EXPECT_DOUBLE_EQ(loops.current()->out, 59.0);
    EXPECT_EQ(loops.setCurrentBeats(8.0, grid120, length), LoopModel::Resize::pastEnd);
    EXPECT_EQ(loops.setCurrentBeats(2.0, grid120, length), LoopModel::Resize::done);
    EXPECT_DOUBLE_EQ(loops.current()->out, 58.0);
    EXPECT_EQ(loops.setCurrentBeats(2.0, noGrid, length), LoopModel::Resize::none);
}

TEST(LoopModel, WithoutAGridALoopScalesInSeconds)
{
    LoopModel loops({loop(0, 1.0, 1.15)});
    loops.startPad(0);
    EXPECT_EQ(loops.scaleCurrent(0.5, noGrid, length), LoopModel::Resize::done);
    EXPECT_NEAR(loops.current()->out, 1.075, 1e-9);
    EXPECT_EQ(loops.scaleCurrent(0.5, noGrid, length), LoopModel::Resize::tooShort);
}

TEST(LoopModel, ScalingLeavesThePadAsSaved)
{
    LoopModel loops({loop(2, 4.0, 6.0)});
    loops.startPad(2);
    ASSERT_EQ(loops.scaleCurrent(0.5, grid120, length), LoopModel::Resize::done);
    EXPECT_DOUBLE_EQ(loops.current()->out, 5.0);
    EXPECT_DOUBLE_EQ(loops.rangeOf(2)->out, 6.0);
    EXPECT_EQ(loops.currentPad(), -1);
    EXPECT_FALSE(loops.dirty()) << "nothing to save";
}

TEST(LoopModel, RemovingARunningPadsLoopLeavesItRunningAsAMemoryLoop)
{
    LoopModel loops({loop(0, 1.0, 2.0)});
    loops.startPad(0);
    loops.removeLoop(0);
    EXPECT_FALSE(loops.hasLoop(0));
    EXPECT_TRUE(loops.running());
    EXPECT_EQ(loops.currentPad(), -1);
    EXPECT_TRUE(loops.dirty());
}

TEST(LoopModel, EditingTheRunningPadsLoopMovesTheCurrentLoop)
{
    LoopModel loops({loop(0, 1.0, 2.0)});
    loops.startPad(0);
    EXPECT_TRUE(loops.setLoop(0, {1.0, 4.0}, length));
    EXPECT_DOUBLE_EQ(loops.current()->out, 4.0);
    EXPECT_FALSE(loops.setLoop(0, {3.0, 3.01}, length)) << "shorter than the minimum";
    EXPECT_DOUBLE_EQ(loops.rangeOf(0)->out, 4.0);
}

TEST(LoopModel, DoubleHalveAndLengthInBeats)
{
    LoopModel loops({loop(0, 1.0, 3.0)}); // 4 beats at 120
    EXPECT_NEAR(*loops.lengthBeats(0, grid120), 4.0, 1e-9);
    EXPECT_FALSE(loops.lengthBeats(0, noGrid).has_value());
    EXPECT_TRUE(loops.scale(0, 0.5, length));
    EXPECT_NEAR(*loops.lengthBeats(0, grid120), 2.0, 1e-9);
    EXPECT_TRUE(loops.scale(0, 2.0, length));
    EXPECT_TRUE(loops.scale(0, 2.0, length));
    EXPECT_NEAR(*loops.lengthBeats(0, grid120), 8.0, 1e-9);
    EXPECT_TRUE(loops.setLengthBeats(0, 16.0, grid120, length));
    EXPECT_NEAR(loops.rangeOf(0)->out, 9.0, 1e-9);
    EXPECT_FALSE(loops.setLengthBeats(0, 16.0, noGrid, length)) << "bars need a grid";
    for (int i = 0; i < 12; ++i)
        loops.scale(0, 0.5, length);
    EXPECT_GE(loops.rangeOf(0)->length(), LoopModel::minSeconds - 1e-9) << "never below the minimum";
}

TEST(LoopModel, MergeKeepsSlotsEightToFifteenAndMemoryLoopsAndTakesTheCuesNameAndColour)
{
    const std::vector<a3t::Loop> file{loop(-1, 30.0, 31.0, "mem"), loop(0, 1.0, 2.0, "old"), loop(9, 20.0, 22.0, "ninth"),
                                      loop(3, 5.0, 6.0)};
    LoopModel loops(file);
    HotCues cues({hot(0, 1.0, "Intro"), hot(3, 5.0)});
    cues.setColour(0, juce::Colour(0xff112233));
    loops.removeLoop(3);
    loops.setLoop(4, {7.0, 8.0}, length);
    cues.put(4, 7.0, length);
    const auto merged = loops.mergedInto(file, cues);
    ASSERT_EQ(merged.size(), 4u);
    EXPECT_EQ(merged[0].name, "mem");
    EXPECT_EQ(merged[0].slot, -1);
    EXPECT_EQ(merged[1].slot, 0);
    EXPECT_EQ(merged[1].name, "Intro") << "the pad's name";
    EXPECT_EQ(merged[1].colour, "#112233");
    EXPECT_EQ(merged[2].slot, 9);
    EXPECT_EQ(merged[2].name, "ninth");
    EXPECT_EQ(merged[3].slot, 4) << "new pads follow";
    EXPECT_DOUBLE_EQ(merged[3].in, 7.0);
}

TEST(LoopModel, MarkSavedClearsDirty)
{
    LoopModel loops;
    loops.setLoop(0, {1.0, 2.0}, length);
    EXPECT_TRUE(loops.dirty());
    loops.markSaved();
    EXPECT_FALSE(loops.dirty());
}

// A pad press with loops (cueloops::press).
TEST(CueLoops, APadThatHoldsALoopJumpsToItsStartAndStartsIt)
{
    HotCues cues({hot(1, 4.0)});
    LoopModel loops({loop(1, 4.0, 6.0)});
    const auto press = cueloops::press(cues, loops, 1, 10.0, length);
    EXPECT_EQ(press.action, HotCues::Action::jump);
    EXPECT_DOUBLE_EQ(press.seconds, 4.0);
    EXPECT_TRUE(press.loopStarted);
    EXPECT_TRUE(loops.running());
    EXPECT_EQ(loops.currentPad(), 1);
}

TEST(CueLoops, APlainCueEndsARunningLoop)
{
    HotCues cues({hot(0, 8.0)});
    LoopModel loops;
    loops.markIn(1.0);
    loops.markOut(2.0, noGrid, false, length);
    const auto press = cueloops::press(cues, loops, 0, 1.5, length);
    EXPECT_EQ(press.action, HotCues::Action::jump);
    EXPECT_FALSE(press.loopStarted);
    EXPECT_TRUE(press.loopEnded);
    EXPECT_FALSE(loops.running());
}

TEST(CueLoops, AnEmptyPadWhileALoopRunsStoresTheLoopThere)
{
    HotCues cues;
    LoopModel loops;
    loops.markIn(1.0);
    loops.markOut(2.0, noGrid, false, length);
    const auto press = cueloops::press(cues, loops, 6, 1.7, length);
    EXPECT_EQ(press.action, HotCues::Action::set);
    EXPECT_DOUBLE_EQ(press.seconds, 1.0) << "the cue at the loop's in, not at the playhead";
    EXPECT_TRUE(press.loopStored);
    EXPECT_TRUE(cues.isSet(6));
    EXPECT_DOUBLE_EQ(cues.timeOf(6), 1.0);
    EXPECT_TRUE(loops.hasLoop(6));
    EXPECT_TRUE(loops.running()) << "the loop plays on";
}

TEST(CueLoops, AnEmptyPadWithoutALoopSetsACueAsBefore)
{
    HotCues cues;
    LoopModel loops;
    const auto press = cueloops::press(cues, loops, 0, 3.0, length);
    EXPECT_EQ(press.action, HotCues::Action::set);
    EXPECT_DOUBLE_EQ(cues.timeOf(0), 3.0);
    EXPECT_FALSE(loops.hasLoop(0));
}

TEST(CueLoops, DeleteRemovesCueAndLoopTogether)
{
    HotCues cues({hot(2, 4.0)});
    LoopModel loops({loop(2, 4.0, 6.0)});
    cues.setDeleteArmed(true);
    const auto press = cueloops::press(cues, loops, 2, 0.0, length);
    EXPECT_EQ(press.action, HotCues::Action::deleted);
    EXPECT_FALSE(cues.isSet(2));
    EXPECT_FALSE(loops.hasLoop(2));
}

TEST(CueLoops, APadLoopWithoutACueGetsOneAtItsStartWithoutMakingTheTrackDirty)
{
    HotCues cues;
    LoopModel loops({loop(3, 4.0, 6.0)});
    cueloops::adoptLoopStarts(cues, loops);
    EXPECT_TRUE(cues.isSet(3));
    EXPECT_DOUBLE_EQ(cues.timeOf(3), 4.0);
    EXPECT_FALSE(cues.dirty());
}

// Names and colours (the CUE page edits them, the pads show them).
TEST(HotCuesLook, NameColourPutAndRemoveMarkDirty)
{
    HotCues cues({hot(0, 1.0, "Intro")});
    EXPECT_EQ(cues.nameOf(0), "Intro");
    cues.setName(0, "Intro");
    EXPECT_FALSE(cues.dirty()) << "the same name changes nothing";
    cues.setName(0, "Drop");
    EXPECT_EQ(cues.nameOf(0), "Drop");
    EXPECT_TRUE(cues.dirty());
    cues.markSaved();
    cues.setName(5, "nowhere");
    EXPECT_FALSE(cues.dirty()) << "an empty pad has no name";
    cues.setColour(0, juce::Colour(0xff4da3ff));
    EXPECT_EQ(cues.colourOf(0), juce::Colour(0xff4da3ff));
    EXPECT_EQ(cues.colourTextOf(0), "#4da3ff");
    EXPECT_TRUE(cues.dirty());
    cues.put(0, 2.0, length);
    EXPECT_DOUBLE_EQ(cues.timeOf(0), 2.0);
    EXPECT_EQ(cues.nameOf(0), "Drop") << "a moved cue keeps its name";
    cues.put(4, 99.0, length);
    EXPECT_LT(cues.timeOf(4), length);
    cues.remove(0);
    EXPECT_FALSE(cues.isSet(0));
}

TEST(CueLoops, LengthsReadAsBarsBeatsOrFractions)
{
    EXPECT_EQ(cueloops::beatsText(16.0), "4 BARS");
    EXPECT_EQ(cueloops::beatsText(4.0), "1 BAR");
    EXPECT_EQ(cueloops::beatsText(2.0), "2 BEATS");
    EXPECT_EQ(cueloops::beatsText(1.0), "1 BEAT");
    EXPECT_EQ(cueloops::beatsText(0.5), "1/2 BEAT");
    EXPECT_EQ(cueloops::beatsText(0.25), "1/4 BEAT");
    EXPECT_EQ(cueloops::beatsText(1.5), "1.50 BEATS");
}

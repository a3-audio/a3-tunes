// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "HotCues.h"

#include <a3t/Model.h>

#include <array>
#include <optional>
#include <vector>

// One deck's loops (plan tunes-loops-plan, 2026-12-12), pure: no window, no player. Two kinds:
//  - the pads' loops: a hot cue pad A to H can hold a loop (the format's `loops` entry of slot 0..7); pressing the
//    pad starts it. Slots 8..15 and memory loops (no slot) are not this model's and pass through a save untouched.
//  - the current loop: the one the deck plays or played last, set by LIVE's IN and OUT (a memory loop, not saved)
//    or by a pad. LOOP ends it while it runs and starts it again from its in while it does not (reloop, decided).
// What the deck does with it (the player's restoreLoop, never setLoop) is the caller's (cueloops::apply).
class LoopModel
{
public:
    static constexpr int pads = HotCues::pads;
    // The shortest loop: a 1/16 note on the grid, this long without one (the player refuses under 10 ms).
    static constexpr double minBeats = 0.25;
    static constexpr double minSeconds = 0.05;

    struct Range
    {
        double in = 0.0, out = 0.0;
        double length() const { return out - in; }
    };

    enum class Out
    {
        started,  // the loop runs from `in`
        noIn,     // OUT without IN
        tooShort  // OUT at or before IN
    };
    enum class Toggle
    {
        none,    // no loop to end or start
        ended,   // the running loop ended, the playhead goes on
        started  // the stored loop runs again from its in
    };

    LoopModel() = default;
    // From a track's loops: slots 0..7 become the pads' loops; the model is clean, nothing runs.
    explicit LoopModel(const std::vector<a3t::Loop>& fileLoops);

    bool hasLoop(int pad) const;
    std::optional<Range> rangeOf(int pad) const;
    // A pad's loop set or moved, held inside the track and at least the minimum long; false (nothing changed) for a
    // loop shorter than that or a pad out of range. The running pad's loop moves the current loop with it.
    bool setLoop(int pad, Range, double lengthSeconds);
    // The pad no longer holds a loop; a running loop of that pad runs on as a memory loop.
    void removeLoop(int pad);
    // ×2 and ÷2 of a pad's loop from its in, never under the minimum nor past the track.
    bool scale(int pad, double factor, double lengthSeconds);
    // A pad's loop `beats` long on the grid; none without a grid.
    bool setLengthBeats(int pad, double beats, hotcues::Grid, double lengthSeconds);
    std::optional<double> lengthBeats(int pad, hotcues::Grid) const;

    // IN: the start of the next loop, already quantised by the caller (hotcues::cueTime).
    void markIn(double seconds);
    std::optional<double> markedIn() const { return marked; }
    // OUT at the playhead: quantised onto the grid's beat when asked (on IN's beat: one beat), lengthened to the
    // minimum, held inside the track; the loop runs and IN is unmarked.
    Out markOut(double playheadSeconds, hotcues::Grid, bool quantize, double lengthSeconds);

    // A loop of `beats` on the grid from `in` (already quantised by the caller); it runs, a marked IN goes. False
    // (nothing changed) without a grid or where it would leave the track.
    bool startBeats(double in, double beats, hotcues::Grid, double lengthSeconds);

    std::optional<Range> current() const { return currentRange; }
    bool running() const { return isRunning; }
    // The pad whose loop is current; -1: a memory loop or none.
    int currentPad() const { return pad; }
    Toggle toggle();
    // A pad that holds a loop: it becomes current and runs. False for a pad without one.
    bool startPad(int pad);
    // A plain cue was pressed: a running loop ends (it stays current for a reloop).
    bool end();
    // The running loop `seconds` further (a beat jump takes it along), its length kept. It is a memory loop then: the pad
    // it came from keeps its loop as saved. False (nothing changed) when none runs or it would leave the track.
    bool moveCurrent(double seconds, double lengthSeconds);
    // The running loop made longer or shorter from its in: by a factor (÷2, ×2) or to `beats` of the grid. A memory loop
    // then, as moveCurrent's: the pad keeps its loop as saved. Refused, nothing changes.
    enum class Resize
    {
        done,
        none,     // no loop runs (or beats without a grid)
        tooShort, // under a quarter beat (without a grid under minSeconds)
        pastEnd   // of the track
    };
    Resize scaleCurrent(double factor, hotcues::Grid, double lengthSeconds);
    Resize setCurrentBeats(double beats, hotcues::Grid, double lengthSeconds);
    // The running loop's length; none without one or without a grid.
    std::optional<double> runningBeats(hotcues::Grid) const;
    // A new track: no current loop, nothing marked.
    void clearCurrent();
    // The running (or current) loop onto a pad that holds none; that pad's loop is current then.
    bool assignCurrentToPad(int pad);

    // The pads' loops of `from` (the CUE page's undo), an edit; the current loop follows its pad's, or runs on as a
    // memory loop when its pad has none any more.
    void takePads(const LoopModel& from);

    bool dirty() const { return changed; }
    void markSaved() { changed = false; }

    // `fileLoops` with the pads' loops put in, each named and coloured as its pad's cue: a pad that was in the file
    // keeps its place and its other fields (unknown keys too) unless it was removed; new ones follow. Every loop that
    // is not of slot 0..7 stays exactly as it is.
    std::vector<a3t::Loop> mergedInto(const std::vector<a3t::Loop>& fileLoops, const HotCues&) const;

private:
    static bool padSlot(const a3t::Loop& loop) { return loop.slot >= 0 && loop.slot < pads; }
    static bool validPad(int p) { return p >= 0 && p < pads; }
    std::optional<Range> held(Range, double lengthSeconds, double minimum) const;
    Resize resizeCurrent(double seconds, hotcues::Grid, double lengthSeconds);

    std::array<std::optional<a3t::Loop>, (size_t)pads> slots;
    std::optional<Range> currentRange;
    std::optional<double> marked;
    bool isRunning = false;
    int pad = -1;
    bool changed = false;
};

// A hot cue pad press with the deck's loops (decided 2026-12-12 and the plan's defaults):
//  - DELETE armed (SHIFT + pad): the cue and its loop go together;
//  - a pad that holds a loop: jump to its in and start the loop;
//  - a plain cue: jump; a running loop ends;
//  - an empty pad while a loop runs: the loop is stored there (the cue at its in), it plays on;
//  - an empty pad otherwise: a cue at `seconds` (HotCues::press).
namespace cueloops
{
struct Press
{
    HotCues::Action action = HotCues::Action::none;
    double seconds = 0.0;
    bool loopStarted = false;
    bool loopEnded = false;
    bool loopStored = false;
};
Press press(HotCues&, LoopModel&, int pad, double seconds, double lengthSeconds);

// A loop's length as a DJ reads it: whole bars of four beats as BARS, else BEATS, under a beat as a fraction
// ("4 BARS", "1 BAR", "2 BEATS", "1/2 BEAT"); anything else in beats with two decimals.
juce::String beatsText(double beats);

// Field-wise, unknown keys included (a3t has no operator== for a loop).
bool same(const a3t::Loop&, const a3t::Loop&);
bool same(const std::vector<a3t::Loop>&, const std::vector<a3t::Loop>&);

// A pad loop the file holds without its hot cue gets one at its in (as read, so the track is not edited).
void adoptLoopStarts(HotCues&, const LoopModel&);
} // namespace cueloops

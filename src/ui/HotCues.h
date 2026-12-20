// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <a3t/Model.h>

#include <juce_graphics/juce_graphics.h>

#include <array>
#include <optional>
#include <vector>

// One deck's eight hot cue pads, A to H = hot cue slots 0..7 of the track's cues (the format's slots
// 8..15 and every other cue kind are not this model's and pass through a save untouched). Pure: no
// window, no player. What a press does to the deck (jump and play) is the caller's, from the Press
// it gets back.
//
// As on a CDJ-3000: an empty pad press sets a cue at the playhead; a set pad press jumps there (the
// caller plays at once, stopped or not). DELETE is a visible toggle: armed, the next press on a set
// pad removes that cue and disarms.
class HotCues
{
public:
    static constexpr int pads = 8;

    enum class Action
    {
        none,    // nothing happened (DELETE armed on an empty pad, or no such pad)
        set,     // a cue was set at `seconds`
        jump,    // go to `seconds` and play
        deleted  // the cue was removed
    };
    struct Press
    {
        Action action = Action::none;
        double seconds = 0.0;
    };

    HotCues() = default;
    // From a track's cues: hot slots 0..7 become pads; the model is clean.
    explicit HotCues(const std::vector<a3t::Cue>& cues);

    bool isSet(int pad) const;
    // Seconds of a set pad; 0 for an empty one.
    double timeOf(int pad) const;
    // The pad's colour (colourOfCue); an empty pad's is the default green.
    juce::Colour colourOf(int pad) const;
    juce::String colourTextOf(int pad) const;
    juce::String nameOf(int pad) const;

    // The CUE page's edits of a set pad (an empty one takes none); each marks the track edited when it changes it.
    void setName(int pad, const juce::String&);
    void setColour(int pad, juce::Colour);
    // A cue on `pad` at `seconds` (held inside the track), set or moved; a moved cue keeps its name and colour.
    void put(int pad, double seconds, double lengthSeconds);
    void remove(int pad);
    // The pads of `from` (the CUE page's undo): an edit of this model; DELETE stays as it is.
    void takePads(const HotCues& from);
    // A cue as the file implies it (a pad loop without its hot cue, cueloops::adoptLoopStarts): not an edit.
    void adopt(int pad, double seconds);

    // A press on `pad`. `seconds` is where an empty pad would set (already quantised by the caller,
    // see hotcues::cueTime); it is held inside [0, length). A track of no length keeps every cue at 0.
    Press press(int pad, double seconds, double lengthSeconds);

    bool deleteArmed() const { return armed; }
    void setDeleteArmed(bool on) { armed = on; }
    void toggleDelete() { armed = !armed; }

    // Edited since it was loaded or last saved.
    bool dirty() const { return changed; }
    void markSaved() { changed = false; }

    // `fileCues` (the track's cues as the file holds them) with the hot pads put in: a pad that was in
    // the file keeps its place and fields (unknown keys too) unless it was deleted; new pads follow
    // the others. Every cue that is not slot 0..7 of the hot kind stays exactly as it is.
    std::vector<a3t::Cue> mergedInto(const std::vector<a3t::Cue>& fileCues) const;

    static juce::String letter(int pad);
    // A cue's colour: its own when it reads (a colour the user or the file set stays), else its role's by its
    // name (CueRoles.h: INTRO white, DROP red, ...), else the manual green.
    static juce::Colour colourOfCue(const a3t::Cue&);
    // The manual role's colour: the CDJ's own cue point green.
    static juce::Colour defaultColour();
    // "#rrggbb" (or "#aarrggbb"), the '#' optional; none for anything else.
    static std::optional<juce::Colour> parseColour(const juce::String&);
    static juce::String colourText(juce::Colour);

private:
    static bool padSlot(const a3t::Cue& cue)
    {
        return cue.kind == a3t::Cue::Kind::hot && cue.slot >= 0 && cue.slot < pads;
    }

    std::array<std::optional<a3t::Cue>, (size_t)pads> slots;
    bool armed = false;
    bool changed = false;
};

namespace hotcues
{
// Field-wise, unknown keys included (a3t has no operator== for a cue).
bool same(const a3t::Cue&, const a3t::Cue&);
bool same(const std::vector<a3t::Cue>&, const std::vector<a3t::Cue>&);

// A grid as the cue snaps to it: beats at firstBeat + n * 60 / bpm; none without a tempo.
struct Grid
{
    double bpm = 0.0;
    double firstBeat = 0.0;
};

// Where a hot cue set at `playheadSeconds` lands: on the grid's nearest beat when `quantize` is on
// and the grid has a tempo, else exactly there; never before the track (a first beat can lie after
// the playhead's nearest beat, which would then be negative).
double cueTime(double playheadSeconds, Grid, bool quantize);
} // namespace hotcues

// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "CueFlag.h"
#include "GridView.h"
#include "HotCues.h"
#include "LoadedTrack.h"
#include "LoopModel.h"
#include "RowHover.h"
#include "TrackEdit.h"
#include "TrackPageBar.h"

#include <juce_gui_basics/juce_gui_basics.h>

#include <array>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <vector>

// The editor's CUE page (mockup tunes-pages-stem-grid-cue, #cue; loops plan slice 6) for the selected deck's pads:
// the zoomed waveform with the grid (GridView), each set pad's flag in its colour and each pad loop as LoopBand's
// band with a handle at either edge; the toolbar; the list of the eight pads A to H (name field, time, bar, cue or
// the loop's length; a tap selects); the detail box of the selected pad (NAME, COLOUR, TYPE CUE | LOOP, IN, OUT,
// LENGTH, ON PRESS).
//
// The toolbar: CUE (SET AT PLAYHEAD, a bar and a beat either way: the cue moves, its loop with it), LOOP (IN and OUT
// at the playhead, the length stepper with its two arrows, x2, /2, MAKE LOOP: the stepper's length from the cue),
// DELETE (cue and loop together), UNDO, REDO, and SAVE (the window's Ctrl+S). The page edits the window's HotCues
// and LoopModel of the deck (it holds neither) and keeps an undo history of its own for them, which starts afresh
// with each track. The handles and flags are dragged; a drag is one undo step. With QUANTIZE on, every time it sets
// lands on the grid's nearest beat. Without an edit (an original-only or damaged file, or no models) nothing works.
// Every size is a share of the window's line.
class CuePage : public juce::Component
{
public:
    enum class Action
    {
        setAtPlayhead,
        barEarlier,
        barLater,
        beatEarlier,
        beatLater,
        loopIn,
        loopOut,
        shorter,
        longer,
        doubleLoop,
        halveLoop,
        makeLoop,
        typeCue,
        deleteCue,
        undo,
        redo,
        save
    };
    enum class Edge
    {
        in,
        out
    };

    CuePage();
    ~CuePage() override;

    void setLineHeight(int);
    // The deck's track, its edit (the grid the page shows and steps on) and its pads; null: read-only.
    void setTrack(std::shared_ptr<const LoadedTrack>, TrackEdit*, HotCues*, LoopModel*);
    // The values again from the models (after an edit elsewhere: a pad pressed, a save).
    void refresh();
    void setPlayheadSeconds(double);
    void setQuantize(bool);

    void select(int pad);
    int selected() const { return selectedPad; }
    void press(Action);
    juce::TextButton& key(Action);
    // What typing a name into pad `pad`'s list field and pressing Return does.
    void typeName(int pad, const juce::String&);
    // A name typed and not yet taken (the list's, the detail box's) goes into the pad.
    void commitTyping();
    // The detail box's swatch `index` (palette::cueColour) onto the selected pad.
    void pickColour(int index);

    // A drag on the waveform, in the page's coordinates: from a handle, a flag (the cue and its loop move), or
    // elsewhere (a seek). What the mouse does, callable from a test.
    void dragFrom(juce::Point<float>);
    void dragTo(juce::Point<float>);
    void dragEnd();

    GridView& view() { return zoomed; }
    TrackPageBar& bar() { return toolbar; }
    juce::TextEditor& nameField(int pad) { return *names[(size_t)pad]; }
    juce::TextEditor& detailName() { return detailNameField; }

    // Geometry and texts, as painted.
    juce::Rectangle<int> flagArea(int pad) const;
    juce::Rectangle<int> loopArea(int pad) const;
    juce::Rectangle<int> handleArea(int pad, Edge) const;
    juce::Rectangle<int> rowArea(int pad) const { return rows[(size_t)pad]; }
    RowHover& rowHover() { return hoveredRow; }
    juce::Rectangle<int> detailArea() const { return detailBox; }
    juce::Rectangle<int> swatchArea(int index) const;
    juce::String timeText(int pad) const;
    juce::String barText(int pad) const;
    juce::String kindText(int pad) const;
    juce::String stepperText() const;

    // An edit of the pads (the window shows them on the deck and puts a running loop into the player).
    std::function<void()> onEdited;
    std::function<void()> onSave;
    std::function<void(const juce::String&)> onStatus;
    std::function<void(double seconds)> onSeek;

    void paint(juce::Graphics&) override;
    void paintOverChildren(juce::Graphics&) override;
    void resized() override;
    void mouseDown(const juce::MouseEvent&) override;
    void mouseDrag(const juce::MouseEvent&) override;
    void mouseUp(const juce::MouseEvent&) override;
    void mouseWheelMove(const juce::MouseEvent&, const juce::MouseWheelDetails&) override;

private:
    struct Snapshot
    {
        HotCues cues;
        LoopModel loops;
    };
    struct Drag
    {
        int pad = -1;
        std::optional<Edge> edge; // none: the flag (the whole cue)
        bool moved = false;
        double grabOffset = 0.0;  // the flag: seconds between the grab and the cue
    };

    void addKey(Action, const juce::String& text, const juce::String& tip, float widthInKeys = 1.0f);
    bool editable() const { return cues != nullptr && loops != nullptr && track != nullptr; }
    std::optional<hotcues::Grid> grid() const;
    double beatSeconds() const;
    double lengthSeconds() const;
    double snapped(double seconds) const;
    bool apply(Action, juce::String& said);
    void remember();
    void edited(const juce::String& said);
    void showKeys();
    void showFields();
    bool moveCue(int pad, double seconds);
    bool setEdge(int pad, Edge, double seconds);
    float viewX(double seconds) const;
    juce::Colour colourOf(int pad) const;
    // Each set pad in view as its marker (CueFlag.h): the mark and where its flag goes; none for the others.
    struct PadFlag
    {
        cueflag::Mark mark;
        cueflag::Placed placed;
    };
    std::array<std::optional<PadFlag>, (size_t)HotCues::pads> padFlags() const;

    std::shared_ptr<const LoadedTrack> track;
    TrackEdit* edit = nullptr;
    HotCues* cues = nullptr;
    LoopModel* loops = nullptr;
    int line = 24;
    double playhead = 0.0;
    bool quantize = false;
    int selectedPad = 0;
    double stepBeats = 16.0;
    std::vector<Snapshot> undoStack, redoStack;
    std::optional<Drag> drag;

    GridView zoomed;
    TrackPageBar toolbar;
    std::map<Action, juce::TextButton*> keys;
    juce::TextButton* stepper = nullptr;
    std::array<std::unique_ptr<juce::TextEditor>, (size_t)HotCues::pads> names;
    juce::TextEditor detailNameField;
    juce::TextButton typeCueKey{"CUE"}, typeLoopKey{"LOOP"};
    juce::Rectangle<int> listBox, detailBox;
    std::array<juce::Rectangle<int>, (size_t)HotCues::pads> rows;
    RowHover hoveredRow;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(CuePage)
};

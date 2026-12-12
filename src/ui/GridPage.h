// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "DeckOverview.h"
#include "GridView.h"
#include "LoadedTrack.h"
#include "TrackEdit.h"
#include "TrackPageBar.h"

#include <juce_gui_basics/juce_gui_basics.h>

#include <functional>
#include <map>
#include <memory>

// The editor's GRID page (mockup tunes-pages-stem-grid-cue, approved 2026-12-12) for the selected deck's file:
// the whole track with the zoomed part framed, the big zoomed waveform with the edited grid (GridView), the toolbar
// and an info box (method, tempo, first beat, state). The toolbar: BPM (its field, -.01 +.01, TAP, x2, /2), SHIFT
// (a beat, 10 ms either way), BAR 1 (SET 1 HERE at the playhead, a bar either way), UNDO, REDO, and TRACK (SAVE,
// REVERT) as on the STEM page. Each key is one undo step of the track's BeatGridEdit (TAPs in a row are one). LOCK
// GRID and RE-ANALYSE are not on it: neither exists in the format or the program yet. Without an edit (an
// original-only or damaged file) the grid is shown and no key works.
class GridPage : public juce::Component
{
public:
    enum class Action
    {
        bpmDown,
        bpmUp,
        tap,
        doubleBpm,
        halveBpm,
        beatEarlier,
        beatLater,
        msEarlier,
        msLater,
        setOne,
        barEarlier,
        barLater,
        undo,
        redo,
        save,
        revert
    };

    GridPage();

    void setLineHeight(int);
    void setTrack(std::shared_ptr<const LoadedTrack>, TrackEdit*);
    // The values again from the edit (after a revert, an undo on the other page, a save).
    void refresh();
    void setPlayheadSeconds(double);

    // What a key does (TAP at the current time); callable from a test.
    void press(Action);
    // TAP at a given time, in seconds of any steady clock.
    void tapAt(double seconds);
    juce::TextButton& key(Action);
    juce::TextEditor& bpmField() { return bpm; }
    // What typing into the BPM field and pressing Return does.
    void typeBpm(const juce::String&);
    // A BPM typed and not yet taken goes into the edit.
    void commitTyping();

    DeckOverview& overview() { return whole; }
    GridView& view() { return zoomed; }
    TrackPageBar& bar() { return toolbar; }
    // The zoomed part's frame over the whole track, in the page's coordinates.
    juce::Rectangle<int> zoomFrame() const;

    // The info box's values.
    juce::String methodText() const;
    juce::String tempoText() const;
    juce::String firstBeatText() const;
    juce::String stateText() const;

    // The grid changed (an edit, an undo): the window gives the deck the new grid.
    std::function<void()> onGridEdited;
    std::function<void()> onSave, onRevert;
    std::function<void(const juce::String&)> onStatus;
    std::function<void(double seconds)> onSeek;

    void paint(juce::Graphics&) override;
    void paintOverChildren(juce::Graphics&) override;
    void resized() override;

private:
    void addKey(Action, const juce::String& text, const juce::String& tip, float widthInKeys = 1.0f);
    bool apply(Action);
    void edited(const juce::String& said);
    void showKeys();
    bool editable() const { return edit != nullptr; }

    std::shared_ptr<const LoadedTrack> track;
    TrackEdit* edit = nullptr;
    int line = 24;
    double playhead = 0.0;
    TapTempo taps;

    DeckOverview whole;
    GridView zoomed;
    TrackPageBar toolbar;
    juce::TextEditor bpm;
    std::map<Action, juce::TextButton*> keys;
    juce::Rectangle<int> wholeBox, infoBox;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(GridPage)
};

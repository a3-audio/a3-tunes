// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "EditPage.h"

#include <a3t/Model.h>
#include <juce_gui_basics/juce_gui_basics.h>

#include <array>
#include <functional>
#include <optional>

// The workflow row's first tile, 1 EVENT (mockup tunes-edit-workflow, 2026-12-17; reworked after the feedback of
// 2026-12-18): the editor knows one kind of event, a shot that also carries its start position and width, so there is
// no type to choose. Under the head the selected event's title with its stem's colour ("Stem 3 · Shot · bar 34.1", or
// "No event selected"); then + NEW (a shot at the playhead, on the editor's stem) and DELETE, DUPLICATE and INVERTED
// (DUPLICATE INVERTED: the selected shot's copy that runs it back, invertedcopy), GOOD (the thumbs-up: the selected
// event is marked good, a toggle that stays lit while it is; unrated is not bad, there is no thumbs-down), MOVE (the selected event a bar or a beat earlier or later) and UNDO REDO: what was the move bar over the tiles.
// Position-only and width events a file brings are still shown and edited; + NEW just makes none.
// It shows what it is told; the window decides what a press does.
class EventTile : public juce::Component
{
public:
    enum class Move
    {
        barBack,
        barForward,
        beatBack,
        beatForward
    };

    struct Shown
    {
        juce::String status;              // the selected event's title; empty: nothing selected
        std::optional<juce::Colour> stem; // the selected event's stem colour
        juce::Colour accent;              // the editor's stem: + NEW
        bool canAdd = false, canEdit = false, canUndo = false, canRedo = false;
        bool canInvert = false; // a shot is selected and editable
        bool good = false;      // the selected event carries a thumbs-up: GOOD stays lit
    };

    EventTile();
    ~EventTile() override;

    void setKeys(const editpage::Keys&);
    void show(const Shown&);

    juce::TextButton& newKey() { return newButton; }
    juce::TextButton& duplicateKey() { return duplicateButton; }
    juce::TextButton& invertedKey() { return invertedButton; }
    juce::TextButton& deleteKey() { return deleteButton; }
    juce::TextButton& goodKey() { return goodButton; }
    juce::TextButton& moveKey(Move);
    juce::TextButton& undoKey() { return undoButton; }
    juce::TextButton& redoKey() { return redoButton; }
    juce::String statusText() const;
    juce::Rectangle<int> statusArea() const { return statusLine; }

    std::function<void()> onNew, onDuplicate, onDuplicateInverted, onDelete, onGood, onUndo, onRedo;
    std::function<void(Move)> onMove;

    // "No event selected": the title without a selection.
    static const juce::String nothingSelected;
    // What an event of `type` is called in the title ("Shot", "Position", "Width reset", ...).
    static juce::String kindWord(a3t::EventType);

    void paint(juce::Graphics&) override;
    void resized() override;

private:
    std::vector<juce::TextButton*> allKeys();

    editpage::Keys keys;
    editpage::KeyLook keyLook; // before the keys that use it: they go last
    Shown last;
    juce::TextButton newButton{"+ NEW"}, duplicateButton{"DUPLICATE"}, invertedButton{"INVERTED"}, deleteButton{"DELETE"}, goodButton{"GOOD"};
    std::array<juce::TextButton, 4> moveButtons;
    juce::TextButton undoButton{"UNDO"}, redoButton{"REDO"};
    juce::Rectangle<int> statusLine, stemMark;

    JUCE_DECLARE_NON_COPYABLE(EventTile)
};

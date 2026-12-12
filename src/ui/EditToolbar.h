// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "EditPage.h"

#include <a3t/Model.h>
#include <juce_gui_basics/juce_gui_basics.h>

#include <array>
#include <functional>
#include <optional>

// The EDIT page's toolbar across the full width (mockup tunes-edit-3d, 2026-12-12): the selected event's title
// with its stem's colour ("Stem 3 · Shot · beat 129", or "No event selected"), then ADD (SHOT, POS SET, POS
// RESET, WIDTH SET, WIDTH RESET at the playhead, on the editor's stem), MOVE (the selected event a bar or a beat
// earlier or later) and DELETE, UNDO, REDO. It shows what it is told; the window decides what a press does.
class EditToolbar : public juce::Component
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
        juce::String title;               // empty: nothing selected
        std::optional<juce::Colour> stem; // the selected event's stem colour
        bool canAdd = false, canEdit = false, canUndo = false, canRedo = false;
    };

    EditToolbar();
    ~EditToolbar() override;

    void setKeys(const editpage::Keys&);
    void show(const Shown&);

    juce::String titleText() const { return title.getText(); }
    juce::TextButton& addKey(a3t::EventType);
    juce::TextButton& moveKey(Move);
    juce::TextButton& deleteKey() { return deleteButton; }
    juce::TextButton& undoKey() { return undoButton; }
    juce::TextButton& redoKey() { return redoButton; }

    std::function<void(a3t::EventType)> onAdd;
    std::function<void(Move)> onMove;
    std::function<void()> onDelete, onUndo, onRedo;

    // "No event selected": the title without a selection.
    static const juce::String nothingSelected;

    void paint(juce::Graphics&) override;
    void resized() override;

private:
    std::vector<juce::TextButton*> allKeys();

    editpage::Keys keys;
    editpage::KeyLook keyLook; // before the keys that use it: it goes last
    juce::Label title;
    std::optional<juce::Colour> stemColour;
    std::array<juce::TextButton, 5> addButtons;
    std::array<juce::TextButton, 4> moveButtons;
    juce::TextButton deleteButton{"DELETE"}, undoButton{"UNDO"}, redoButton{"REDO"};
    juce::Rectangle<int> stemMark, addCaption, moveCaption;
    std::array<juce::Rectangle<int>, 3> separators;

    JUCE_DECLARE_NON_COPYABLE(EditToolbar)
};

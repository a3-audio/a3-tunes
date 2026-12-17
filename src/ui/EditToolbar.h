// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "EditPage.h"

#include <a3t/Model.h>
#include <juce_gui_basics/juce_gui_basics.h>

#include <array>
#include <functional>
#include <optional>

// The EDIT page's toolbar across the full width, over the polar view and the lanes (mockup tunes-edit-workflow,
// 2026-12-17: the bar the title and UNDO REDO sit in): the selected event's title with its stem's colour ("Stem 3 ·
// Shot · beat 129", or "No event selected"), MOVE (the selected event a bar or a beat earlier or later), UNDO, REDO.
// Adding and deleting are the workflow row's EVENT tile. It shows what it is told; the window decides what a press does.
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
        bool canEdit = false, canUndo = false, canRedo = false;
    };

    EditToolbar();
    ~EditToolbar() override;

    void setKeys(const editpage::Keys&);
    void show(const Shown&);

    juce::String titleText() const { return title.getText(); }
    juce::TextButton& moveKey(Move);
    juce::TextButton& undoKey() { return undoButton; }
    juce::TextButton& redoKey() { return redoButton; }

    std::function<void(Move)> onMove;
    std::function<void()> onUndo, onRedo;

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
    std::array<juce::TextButton, 4> moveButtons;
    juce::TextButton undoButton{"UNDO"}, redoButton{"REDO"};
    juce::Rectangle<int> stemMark, moveCaption;
    std::array<juce::Rectangle<int>, 2> separators;

    JUCE_DECLARE_NON_COPYABLE(EditToolbar)
};

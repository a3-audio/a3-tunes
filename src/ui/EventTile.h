// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "DoubleTap.h"
#include "EditPage.h"

#include <a3t/Model.h>
#include <juce_gui_basics/juce_gui_basics.h>

#include <array>
#include <functional>

// The workflow row's first tile, 1 EVENT (mockup tunes-edit-workflow, 2026-12-17): which type a new event is
// (SHOT | POS | WIDTH, the tile's own choice; a double-tap on POS or WIDTH adds that one's reset, back home, at the
// playhead), + NEW (one of that type at the playhead, on the editor's stem),
// DUPLICATE and DELETE (the selected event), and at its foot where the selected event is ("Stem 3 · bar 34.1").
// It shows what it is told; the window decides what a press does.
class EventTile : public juce::Component
{
public:
    struct Shown
    {
        juce::String foot;                // the selected event's stem and bar; empty: nothing selected
        juce::Colour accent;              // the editor's stem: the lit type and + NEW
        bool canAdd = false, canEdit = false;
    };

    EventTile();
    ~EventTile() override;

    void setKeys(const editpage::Keys&);
    void show(const Shown&);

    // SHOT, POS (a position, setpos) or WIDTH (setwidth); any other type gives SHOT's key.
    DoubleTapKey& typeKey(a3t::EventType);
    a3t::EventType chosenType() const { return chosen; }
    juce::TextButton& newKey() { return newButton; }
    juce::TextButton& duplicateKey() { return duplicateButton; }
    juce::TextButton& deleteKey() { return deleteButton; }
    juce::String footText() const { return last.foot; }

    std::function<void(a3t::EventType)> onNew;
    std::function<void()> onDuplicate, onDelete;
    // A double-tap on POS or WIDTH: that type's reset (resetpos, resetwidth) is to be added.
    std::function<void(a3t::EventType)> onReset;

    void paint(juce::Graphics&) override;
    void resized() override;

private:
    std::vector<juce::TextButton*> allKeys();
    void choose(a3t::EventType);

    editpage::Keys keys;
    editpage::KeyLook keyLook, newLook; // before the keys that use them: they go last
    Shown last;
    a3t::EventType chosen = a3t::EventType::shot;
    std::array<DoubleTapKey, 3> typeButtons;
    juce::TextButton newButton{"+ NEW"}, duplicateButton{"DUPLICATE"}, deleteButton{"DELETE"};

    JUCE_DECLARE_NON_COPYABLE(EventTile)
};

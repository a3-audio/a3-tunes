// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "EditPage.h"

#include <juce_gui_basics/juce_gui_basics.h>

#include <functional>

// The workflow row's last tile, 8 NEXT (mockup tunes-edit-workflow, 2026-12-17): where the selected event stands
// ("event 3 of 7"), NEXT and PREV, one size, that select the next or the last event in the document's order, and at its
// foot which one NEXT takes ("next: Stem 2 · bar 38.1"). It shows what it is told; the window decides what a press does.
class NextTile : public juce::Component
{
public:
    struct Shown
    {
        juce::String count, next;
        bool canNext = false, canPrev = false;
    };

    NextTile();
    ~NextTile() override;

    void setKeys(const editpage::Keys&);
    void show(const Shown&);

    juce::TextButton& nextKey() { return nextButton; }
    juce::TextButton& prevKey() { return prevButton; }
    juce::String countText() const { return last.count; }
    juce::String nextText() const { return last.next; }

    static constexpr const char* badge = "8";

    std::function<void()> onNext, onPrev;

    void paint(juce::Graphics&) override;
    void resized() override;

private:
    editpage::Keys keys;
    editpage::KeyLook keyLook; // before the keys that use it: it goes last
    Shown last;
    juce::TextButton nextButton, prevButton;
    juce::Rectangle<int> countArea;

    JUCE_DECLARE_NON_COPYABLE(NextTile)
};

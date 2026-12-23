// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "DeckTime.h"

#include <juce_gui_basics/juce_gui_basics.h>

#include <functional>

// The Settings window's page PLAY > Decks: how the decks behave under the DJ's hands. Load Lock, which time a deck shows
// large, and how many seconds before the end the time turns orange and blinks. It says what was chosen; the panel saves it
// and shows the result again (show), as the zone chapters do.
class DecksChapter : public juce::Component
{
public:
    static constexpr int rows = 5;

    explicit DecksChapter(float captionShare = 0.28f);

    struct Shown
    {
        bool loadLock = true;
        decktime::Mode timeMode = decktime::Mode::remain;
        decktime::Limits limits;
    };
    // A field that is being typed into keeps what stands in it.
    void show(const Shown&);

    std::function<void(bool)> onLoadLock;
    std::function<void(decktime::Mode)> onTimeMode;
    std::function<void(const decktime::Limits&)> onLimits;

    bool loadLockShown() const { return loadLock.getToggleState(); }
    decktime::Mode timeModeShown() const { return shown.timeMode; }
    juce::TextButton& elapsedKey() { return elapsed; }
    juce::TextEditor& warningField() { return warning; }
    juce::TextEditor& blinkField() { return blink; }
    // As typed, then Return.
    void enterSeconds(juce::TextEditor& field, const juce::String& text);

    void resized() override;

private:
    // What a field holds becomes its limit; nothing typed leaves it as it was.
    void commit(juce::TextEditor&);
    void showLimits();

    float captionShare;
    Shown shown;
    juce::Label heading{{}, "DECKS"}, lockCaption{{}, "Load Lock"}, timeCaption{{}, "Large time"},
        warningCaption{{}, "Orange at"}, blinkCaption{{}, "Blinks at"};
    juce::Label warningNote{{}, "seconds before the end (0: never)"}, blinkNote{{}, "seconds before the end (0: never)"};
    juce::ToggleButton loadLock{"A playing deck keeps its track; SHIFT loads anyway"};
    juce::TextButton remain{"REMAIN"}, elapsed{"ELAPSED"};
    juce::TextEditor warning{"Orange at"}, blink{"Blinks at"};
};

// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "DeckLamps.h"
#include "DualView.h"
#include "ModeSwitch.h"
#include "PressEdges.h"
#include "StripModel.h"

#include <juce_gui_basics/juce_gui_basics.h>

#include <functional>
#include <optional>

// One deck's compact header on the PLAY page: its letter, the title, the remaining time large and the elapsed one small
// (a tap on them swaps the two; the length is their tooltip's), PLAY, CUE and the tempo (the grid's BPM at the deck's
// speed; "-" without a grid). The selected deck's header is outlined; a click anywhere on it but its keys and times
// selects that deck. It shows what it is told; the window decides what a press does.
class DeckHeader : public juce::Component, public juce::SettableTooltipClient
{
public:
    struct Shown
    {
        bool loaded = false;
        juce::String title;
        double seconds = 0.0, lengthSeconds = 0.0;
        double remainingSeconds = 0.0; // on the clock on the wall (decktime::remaining)
        decktime::Mode timeMode = decktime::Mode::remain;
        bool playing = false;
        std::optional<double> bpm; // none: no grid
        juce::String tempoChange;  // how far the tempo is off the grid's and whom it follows, beside the title bar's BPM
        std::optional<double> beat; // the playhead in beats; none: no grid (the title bar's bar)
    };

    explicit DeckHeader(const juce::String& letter);

    void show(const Shown&);
    // PLAY's and CUE's lights, and the end warning on the remaining time.
    void showLamps(const DeckLamps&);
    void setSelected(bool);
    // The time over the tempo, in a smaller font and a column of its own: for a header under half the
    // page wide (the dual view). Off: side by side across the header's width (the EDIT page).
    void setStacked(bool);
    bool isStacked() const { return stacked; }
    // The PLAY page's title across its deck (mockup "Raised", 2026-12-23): the letter, the title, the tempo and its
    // change, the time over the bar, S|O. No keys (the tempo row has them) and no ground: the window paints its tile.
    void setTitleBar(bool);
    // Where they stand (dualview::layoutFor's), in the header's own coordinates.
    void setTitleParts(const dualview::TitleParts&);
    // S|O, the title bar's: STEMS (off) or ORIGINAL (on). A click asks for the other mode; showMode shows what plays.
    juce::Button& modeSwitch() { return mode; }
    void showMode(bool loaded, bool stemsAvailable, StripMode);
    std::function<void(StripMode)> onMode;
    // Deck B: the letter at the right end, the texts right-aligned.
    void setMirrored(bool);
    bool keysShown() const { return playButton.isVisible(); }
    juce::Rectangle<int> letterArea() const;
    // "bar 43.4": the bar and the beat in it, counted from 1, four beats a bar.
    static juce::String barText(double beat);
    bool selected() const { return isSelected; }

    juce::String letterText() const { return letter; }
    juce::String titleText() const { return title.getText(); }
    juce::String timeText() const { return time.getText(); }         // the large one
    juce::String sideTimeText() const { return sideTime.getText(); } // the small one
    juce::String tempoText() const { return tempo.getText(); }
    juce::String barShown() const { return bar.getText(); }
    juce::String playText() const { return playButton.getButtonText(); }
    bool keysEnabled() const { return playButton.isEnabled(); }
    const juce::Label& titleLabel() const { return title; }
    const juce::Label& timeLabel() const { return time; }
    const juce::Label& sideTimeLabel() const { return sideTime; }
    const juce::Label& tempoLabel() const { return tempo; }
    const juce::Label& barLabel() const { return bar; }

    // What a click does, callable from a test.
    void pressPlay();
    void pressCue(); // down and up again
    void pressSelect();
    // A click at `point` (the header's coordinates): a key presses it, the time swaps, anywhere else selects.
    void clickAt(juce::Point<float> point);
    juce::Rectangle<int> playArea() const { return playButton.getBounds(); }
    juce::Rectangle<int> cueArea() const { return cueButton.getBounds(); }

    std::function<void()> onSelect, onPlay;
    std::function<void()> onTimeTap; // the other time large
    std::function<void(bool down)> onCue; // held it previews: its press and its release

    void paint(juce::Graphics&) override;
    void resized() override;
    void mouseDown(const juce::MouseEvent&) override;
    void mouseUp(const juce::MouseEvent&) override;
    juce::String getTooltip() override;
    void visibilityChanged() override { cueEdges.check(); }

    static juce::String clock(double seconds); // m:ss.t

private:
    const juce::String letter;
    juce::Label title, time, sideTime, tempo, bar;
    juce::Rectangle<int> timeArea; // both times and what stands with them: what a tap swaps
    bool timePressed = false;
    juce::TextButton playButton{"PLAY"}, cueButton{"CUE"};
    PressEdges cueEdges{cueButton};
    ModeSwitch mode;
    dualview::TitleParts parts;
    bool isSelected = false;
    bool stacked = false;
    bool titleBar = false;
    bool mirrored = false;
    Shown last;

    void layTitleBar();
    juce::Label& remainingLabel() { return last.timeMode == decktime::Mode::remain ? time : sideTime; }
    void alignTexts();
};

// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "DeckLamps.h"
#include "PressEdges.h"

#include <juce_gui_basics/juce_gui_basics.h>

#include <functional>
#include <optional>

// One deck's compact header on the PLAY page: its letter, the title, time and length, PLAY, CUE
// and the tempo (the grid's BPM at the deck's speed; "-" without a grid). The selected deck's
// header is outlined; a click anywhere on it but its keys selects that deck. It shows what it is
// told; the window decides what a press does.
class DeckHeader : public juce::Component, public juce::SettableTooltipClient
{
public:
    struct Shown
    {
        bool loaded = false;
        juce::String title;
        double seconds = 0.0, lengthSeconds = 0.0;
        bool playing = false;
        std::optional<double> bpm; // none: no grid
        std::optional<double> beat; // the playhead in beats; none: no grid (the title bar's bar)
    };

    explicit DeckHeader(const juce::String& letter);

    void show(const Shown&);
    void showLamps(const DeckLamps& lamps) { decklamps::show(lamps, playButton, cueButton); }
    void setSelected(bool);
    // The time over the tempo, in a smaller font and a column of its own: for a header under half the
    // page wide (the dual view). Off: side by side across the header's width (the EDIT page).
    void setStacked(bool);
    bool isStacked() const { return stacked; }
    // The PLAY page's title bar (mockup play-mirrored, 2026-12-09): the letter, the title, then time / length
    // and the bar in a smaller, dim font; no keys and no tempo (the tempo row has them).
    void setTitleBar(bool);
    // Deck B: the letter at the right end, the texts right-aligned.
    void setMirrored(bool);
    bool keysShown() const { return playButton.isVisible(); }
    juce::Rectangle<int> letterArea() const;
    // "bar 43.4": the bar and the beat in it, counted from 1, four beats a bar.
    static juce::String barText(double beat);
    bool selected() const { return isSelected; }

    juce::String letterText() const { return letter; }
    juce::String titleText() const { return title.getText(); }
    juce::String timeText() const { return time.getText(); }
    juce::String tempoText() const { return tempo.getText(); }
    juce::String playText() const { return playButton.getButtonText(); }
    bool keysEnabled() const { return playButton.isEnabled(); }
    const juce::Label& titleLabel() const { return title; }
    const juce::Label& timeLabel() const { return time; }
    const juce::Label& tempoLabel() const { return tempo; }

    // What a click does, callable from a test.
    void pressPlay();
    void pressCue(); // down and up again
    void pressSelect();
    // A click at `point` (the header's coordinates): a key presses it, anywhere else selects.
    void clickAt(juce::Point<float> point);
    juce::Rectangle<int> playArea() const { return playButton.getBounds(); }
    juce::Rectangle<int> cueArea() const { return cueButton.getBounds(); }

    std::function<void()> onSelect, onPlay;
    std::function<void(bool down)> onCue; // held it previews: its press and its release

    void paint(juce::Graphics&) override;
    void resized() override;
    void mouseDown(const juce::MouseEvent&) override;
    void visibilityChanged() override { cueEdges.check(); }

    static juce::String clock(double seconds); // m:ss.t

private:
    const juce::String letter;
    juce::Label title, time, tempo;
    juce::TextButton playButton{"PLAY"}, cueButton{"CUE"};
    PressEdges cueEdges{cueButton};
    bool isSelected = false;
    bool stacked = false;
    bool titleBar = false;
    bool mirrored = false;
    Shown last;

    void layTitleBar(juce::Rectangle<int> area, int height, int gap);
};

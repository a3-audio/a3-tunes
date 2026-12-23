// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "BeatJump.h"
#include "PressEdges.h"

#include <juce_gui_basics/juce_gui_basics.h>

#include <functional>

// LIVE's BEAT JUMP tile under a deck's hot cue pads: back, the size in beats, forward; back is at the left on both decks,
// as time runs. An arrow acts when it is touched, as a pad does, and once a touch; a tap on the size steps it. It shows
// what it is told and says what was pressed; the window jumps, saves the size and paints the tile's ground.
class JumpTile : public juce::Component
{
public:
    explicit JumpTile(const juce::String& deckLetter);

    struct Shown
    {
        bool usable = false; // a track with a beat grid
        int beats = beatjump::defaultBeats;
    };
    void show(const Shown&);
    // The gap round the keys and between them, the page's one.
    void setGap(int);

    juce::Button& backKey() { return back; }
    juce::Button& forwardKey() { return forward; }
    juce::TextButton& sizeKey() { return size; }

    std::function<void(beatjump::Direction)> onJump;
    std::function<void(int beats)> onSize;

    void resized() override;
    void visibilityChanged() override;

private:
    // A triangle on a key, a path: no font has to have the sign.
    class ArrowKey : public juce::Button
    {
    public:
        ArrowKey(const juce::String& name, beatjump::Direction);
        void paintButton(juce::Graphics&, bool highlighted, bool down) override;

    private:
        const beatjump::Direction direction;
    };

    Shown shown;
    int gap = 0;
    ArrowKey back, forward;
    juce::TextButton size;
    PressEdges backEdges{back}, forwardEdges{forward};

    JUCE_DECLARE_NON_COPYABLE(JumpTile)
};

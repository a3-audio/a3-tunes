// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "EditPage.h"
#include "HotCues.h"
#include "KeyFace.h"

#include <juce_gui_basics/juce_gui_basics.h>

#include <array>
#include <functional>
#include <optional>

// One deck's row of hot cue pads, A to H, and the DELETE toggle before them (the CDJ-3000's hot cue
// buttons and CALL/DELETE). Each is a key like every other: a set pad is lit in its cue's colour and
// shows its time, an empty one is a plain key with its letter. The armed DELETE is lit, so what a press on a pad will do is always on the screen.
// It shows what it is told (HotCues); the window decides what a press does. Pads of an empty deck
// are disabled and take no press. A pad acts when it is touched, not when it is let go, and shows
// pressed for as long as it is held.
class HotCuePads : public juce::Component, public juce::SettableTooltipClient
{
public:
    explicit HotCuePads(const juce::String& deckLetter);

    void show(const HotCues&, bool deckLoaded);

    // What a press does, callable from a test.
    void pressPad(int pad);
    void pressDelete();
    // A click at `point` (this component's coordinates): a pad, the DELETE key, or nothing.
    void clickAt(juce::Point<float> point);

    juce::Rectangle<int> padArea(int pad) const;
    // Where a pad's letter and its time are written, inside the pad: side by side on a wide pad, the letter over
    // the time on one hardly wider than tall (a tile's, where BEAT JUMP takes no room).
    juce::Rectangle<int> letterArea(int pad) const;
    juce::Rectangle<int> timeArea(int pad) const;
    // Whether a set pad has room for its time beside or under its letter; without it only the letter is written.
    bool timeFits(int pad) const;
    juce::Rectangle<int> deleteArea() const;
    // The DELETE label's font: a key label's size, smaller where the key is narrow so the word fits.
    juce::FontOptions deleteFont() const;
    // PLAY's HOTCUE tile: the pads in two columns of four rows, each keyWidth x padHeight, a gap between and around
    // them; no DELETE key (SHIFT and a pad deletes). The window paints the tile's ground. EDIT keeps the row.
    void setTileGrid(int keyWidth, int padHeight, int gap);
    // EDIT's HOTCUES tile, the workflow row's last (mockup tunes-edit-workflow, 2026-12-17): the tile's box with
    // "HOTCUES · JUMP" at its top, the pads in two columns of four rows filling `pads` (this component's coordinates;
    // what the tile leaves above LISTEN EVENT); no DELETE.
    void setEditTile(const editpage::Keys&, juce::Rectangle<int> pads);
    // Deck B: DELETE at the right end (outermost), the pads still A to H left to right.
    void setMirrored(bool);
    bool padSet(int pad) const { return pad >= 0 && pad < HotCues::pads && shown[(size_t)pad].set; }
    juce::Colour padColour(int pad) const { return shown[(size_t)pad].colour; }
    juce::String padText(int pad) const;
    // A named pad's own tooltip ("B: Drop"); empty for an unnamed or empty pad (the row's tip is shown).
    juce::String padTip(int pad) const;
    juce::String getTooltip() override;
    bool deleteLit() const { return deleteIsArmed; }
    bool enabled() const { return usable; }

    std::function<void(int pad)> onPad;
    std::function<void()> onDelete;

    void paint(juce::Graphics&) override;
    void mouseDown(const juce::MouseEvent&) override;
    void mouseUp(const juce::MouseEvent&) override;
    void mouseMove(const juce::MouseEvent&) override;
    void mouseExit(const juce::MouseEvent&) override;

private:
    // What can be touched: a pad by its number, or DELETE.
    static constexpr int nothing = -1, deleteKey = HotCues::pads;
    int partAt(juce::Point<float>) const;
    juce::Rectangle<int> areaOf(int part) const;
    void setPart(int& which, int part);
    keyface::Face faceFor(int part, bool lit, juce::Colour) const;
    void paintGround(juce::Graphics&) const;
    void paintDelete(juce::Graphics&) const;
    void paintPad(juce::Graphics&, int pad) const;
    juce::FontOptions timeFont(int pad) const;
    juce::String timeText(int pad) const;
    int held = nothing, under = nothing; // under a finger or a pressed mouse; under a mouse
    void showTooltip();
    bool mirrored = false;
    int tileKeyWidth = 0, tileKeyHeight = 0, tileGap = 0; // 0: the row
    bool tiled() const { return tileKeyWidth > 0; }
    int tileColumns = 2;
    std::optional<editpage::Keys> editKeys; // EDIT's HOTCUES tile
    juce::Rectangle<int> editPads;
    juce::Point<int> tileOrigin() const;
    struct Pad
    {
        bool set = false;
        juce::Colour colour;
        double seconds = 0.0;
        juce::String name;
    };

    const juce::String letter;
    std::array<Pad, (size_t)HotCues::pads> shown;
    bool deleteIsArmed = false;
    bool usable = false;
};

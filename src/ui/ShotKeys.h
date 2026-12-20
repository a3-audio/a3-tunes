// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <MotionLite.h>
#include <StemEvents.h>

#include <juce_gui_basics/juce_gui_basics.h>

#include <array>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <set>
#include <vector>

class DeckMotion;
class EventDocument;

// A3 Tunes' one-shot keys (plan 11, Stage 7.3) for the editor's stem: ORBIT, CROSS, RISE, SCAT, the
// stem's length, direction and tempo, as a row of on-screen keys with the deck's
// faces (StemDeck's OneShotKeys) and on the keyboard:
//   O C R S          ORBIT CROSS RISE SCAT (the deck's pad names); with SHIFT: now, not at the next bar
//   - +              shorter, longer (the deck's length keys)
//   Left Right       reversed, forward (the deck's sideways swipe)
//   Up Down          faster, slower (the deck's swipe up and down)
//   1 2 3 4          the editor's stem (the panel's stem keys)
// A press goes into the deck's shot engine (DeckMotion, the preview's), so it is heard as on the
// deck. With 3D REC armed it is also recorded, as the deck records (StemDeck's DeckHost::recordPress,
// through a3-analysis' ShotRecorder): while playing, a press that starts or arms a shot becomes an
// event where it will start (the next bar's first beat; SHIFT: the beat now, snapped by QUANTIZE, the
// window's one switch in the header: Host::quantize); while paused it only places one at the playhead (the
// nearest beat with QUANTIZE) and plays
// nothing. In the editor (Host::editing) a paused deck places so without REC too: the editor is
// where events are set, so a press there never just arms a shot nobody hears. A placed event is
// selected, as the deck selects it. One press is one undo step of the document. Refused: SLOT TAKEN, LIST FULL, NO GRID, as
// the deck's strip says it (NO GRID also after a press on a track without a grid, whose REC is
// dark). Keys are not taken while a text field has the keyboard, and a key held
// down presses once (the keyboard's repeat is not a press).
class ShotKeys : public juce::Component
{
public:
    // What the keys work on, asked at each press: the window's.
    struct Host
    {
        std::function<DeckMotion*()> motion;      // null: no preview, the keys do nothing
        std::function<EventDocument*()> document; // null: no track
        std::function<int()> stem;                // the editor's stem
        std::function<bool()> playing;
        std::function<double()> beatNow;          // the playhead's beat; not finite without a grid
        std::function<bool()> recArmed;           // 3D REC
        std::function<bool()> editing;            // the editor is shown: a standing deck places without REC
        std::function<bool()> typing;             // a text field has the keyboard
        // Whether this press is a SHIFT press, given the keyboard's Shift: the deck's SHIFT latch, taken
        // (PLAY's SHIFT tile). Unset: the keyboard's Shift alone.
        std::function<bool(bool keyboardShift)> shift;
        // The window's QUANTIZE (Quantize::shotsOnBeat): a recorded or placed shot on the beat. Unset: on.
        std::function<bool()> quantize;
    };

    explicit ShotKeys(Host);
    ~ShotKeys() override;

    enum class Outcome
    {
        ignored,   // no preview, no stem, or typing
        played,    // into the shot engine, not recorded
        recorded,  // played and recorded
        placed,    // recorded only (paused)
        refused,   // the shot engine's queue is full: neither played nor recorded
        slotTaken, // played (when playing), not recorded
        listFull,
        noGrid
    };
    // A shape key. `shift`: now, not at the next bar.
    Outcome press(motionlite::Shape, bool shift);
    // The keyboard: true when the key is one of the keys above (also a held key's repeat).
    bool takeKey(const juce::KeyPress&);
    // The window's keyStateChanged: forgets the keys no longer held.
    void keysReleased();

    void shorter();
    void longer();
    void setReversed(bool);
    void faster();
    void slower();
    bool quantize() const { return host.quantize ? host.quantize() : true; }
    // A deck row of deck B: A's mirror image (the caption at the right end, the tempo first).
    void setMirrored(bool);
    // The row the keyboard works on (the selected deck's): outlined in the selection's colour.
    bool active() const { return isActive; }
    void setActive(bool);
    // A deck's own row under its overview (PLAY): "3D EVENTS" at its left and the keys spread over the
    // narrower width; off, the EDIT page's row across the page.
    void setDeckRow(bool);
    bool deckRow() const { return isDeckRow; }
    // LIVE's 3D tile (as a deck row, no caption): the keys in two columns of four rows, each keyWidth x
    // keyHeight with a gap between and around them, from the top CROSS SCAT / ORBIT RISE / the SPEED stepper over
    // two cells / the length stepper over two cells (QUANTIZE is the header's). 0: not a tile.
    void setTileGrid(int keyWidth, int keyHeight, int gap);
    // SPEED is a stepper like the length: the key right faster, left slower, the readout between.
    juce::TextButton& slowerKey() { return slowerButton; }
    juce::TextButton& fasterKey() { return fasterButton; }
    juce::String speedText() const { return tempoLabel.getText(); }
    juce::String lengthText() const { return lengthLabel.getText(); }
    juce::Rectangle<int> speedReadoutBounds() const { return tempoLabel.getBounds(); }
    juce::Rectangle<int> lengthReadoutBounds() const { return lengthLabel.getBounds(); }
    juce::TextButton& shorterKey() { return shorterButton; }
    juce::TextButton& longerKey() { return longerButton; }

    // The last refusal (SLOT TAKEN, LIST FULL, NO GRID); empty after a press that went through.
    juce::String note() const { return noteLabel.getText(); }
    // The faces from what the shot engine last did (the window's timer).
    void refresh();

    // A shot went into the document: the window shows it.
    std::function<void()> onRecorded;
    // A stem key (0..3): the window selects the editor's stem.
    std::function<void(int stem)> onStemKey;
    // An on-screen key of this row was pressed, before it acts: the window selects the row's deck.
    std::function<void()> onTouched;

    juce::TextButton& pad(motionlite::Shape shape) { return pads[(size_t)shape]; }

    // The deck's faces (StemDeck's OneShotKeys): ORBIT's is its letter and direction.
    static juce::String shapeName(motionlite::Shape, bool reversed = false);
    static juce::String lengthName(double bars); // "¼ BAR", "½ BAR", "1 BAR", "4 BARS"
    static juce::String speedName(a3t::NoteValue speed); // "1/4", "1/8T", "1/2.", "2 bars"
    static juce::String speedName(std::optional<a3t::NoteValue> stemSpeed); // unset: "AUTO", each shape's own
    // What a stepper's small readout shows (2026-12-12): the number alone, "½" or "4".
    static juce::String bareLength(double bars);

    void paint(juce::Graphics&) override;
    void resized() override;

private:
    Outcome record(const std::optional<stemevents::Event>&, Outcome done);
    Outcome refuse(Outcome, const juce::String& note);
    bool shapeKey(const juce::KeyPress&);
    bool setKey(const juce::KeyPress&);
    int stemNow() const;
    void touched();
    void setNote(const juce::String&);
    void showCaption();
    void layoutDeckRow();
    class KeyLook;
    struct RowPart
    {
        juce::Component* component;
        juce::String word;
        bool isKey;
    };
    std::vector<RowPart> deckRowParts();
    static float partWidth(const RowPart&, const juce::Font&);
    static float deckRowWidth(const std::vector<RowPart>&, const juce::Font&);
    std::vector<juce::TextButton*> keys();

    Host host;
    std::unique_ptr<KeyLook> keyLook; // before the keys that use it: it goes last
    std::array<juce::TextButton, 4> pads;
    juce::TextButton shorterButton, longerButton, slowerButton, fasterButton;
    int tileKeyWidth = 0, tileKeyHeight = 0, tileGap = 0; // 0: not a tile
    bool tiled() const { return tileKeyWidth > 0; }
    void layoutTile();
    juce::Rectangle<int> stepperArea() const;
    juce::Rectangle<int> speedArea() const;
    bool shifted(bool keyboardShift) const;
    bool mirrored = false;
    juce::Label lengthLabel, tempoLabel, noteLabel, captionLabel{{}, "3D EVENTS"};
    bool isActive = false;
    bool isDeckRow = false;
    std::set<int> held; // key codes pressed and not yet released

    JUCE_DECLARE_NON_COPYABLE(ShotKeys)
};

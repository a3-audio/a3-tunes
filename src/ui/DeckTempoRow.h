// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "BeatLoop.h"
#include "DeckLamps.h"
#include "PitchBend.h"
#include "PressEdges.h"
#include "TempoModel.h"

#include <juce_gui_basics/juce_gui_basics.h>

#include <functional>
#include <memory>
#include <optional>

namespace desk
{
class KnobLook;
}

// A deck's tempo row under its overview (mockup play-mirrored, 2026-12-09), one line from the mixer
// outwards: PLAY, CUE, SYNC, MASTER, KEY (key lock), the range key (±8 / ±16 / ±50 %), the pitch pot and the
// readout (the grid's BPM times the tempo over the percentage). Deck A's mixer is at its right, so A reads
// right to left; deck B (setMirrored) is its mirror image. The pot: 0 % straight up, clockwise faster, a
// double click returns it to 0 % (RESET's job before; the key stays for its tests and is not shown). The row holds the fader's TempoModel; the window applies what it reports to the deck's player. While
// the deck follows (synced) the fader is greyed and the readout shows the tempo it follows, with whom it
// follows; a synced deck that leads (the master) keeps its fader. Keys and readout are as wide as their words;
// where the top line is too narrow for the words at the keys' letters, the letters get smaller.
class DeckTempoRow : public juce::Component
{
public:
    explicit DeckTempoRow(int deck);
    ~DeckTempoRow() override;

    juce::TextButton& syncKey() { return sync; }
    juce::TextButton& masterKey() { return master; }
    juce::TextButton& keyLockKey() { return keyLock; }
    juce::TextButton& rangeKey() { return range; }
    juce::TextButton& resetKey() { return reset; }
    juce::TextButton& playKey() { return play; }
    juce::TextButton& cueKey() { return cue; }
    juce::TextButton& loadKey() { return load; }
    // The PITCH tile's loop keys (decided 2026-12-12): LOOP right of the pot, IN and OUT in the last row.
    juce::TextButton& loopKey() { return loop; }
    juce::TextButton& loopInKey() { return loopIn; }
    juce::TextButton& loopOutKey() { return loopOut; }
    // The beat loop's size in beats beside LOOP: a tap steps it, as BEAT JUMP's.
    juce::TextButton& loopSizeKey() { return loopSize; }
    // The bend keys, a tile's: − and + left and right of the pot, on both decks (2026-12-23). They act while held.
    juce::TextButton& slowerKey() { return slower; }
    juce::TextButton& fasterKey() { return faster; }
    // PLAY's two tiles (mockup play-tiles, 2026-12-12) instead of the one line: the component spans both (PITCH
    // and PLAY side by side, a gap between), each tile two key columns and four rows of keyWidth x keyHeight with
    // a gap between and around them. PLAY: SYNC MASTER / CUE / PLAY / LOAD. PITCH: −, the pot, + / the range and KEY /
    // LOOP and the beat loop's size / IN and OUT. The readout is the deck's title's (DeckHeader), the tiles' ground the window's. Deck A: PITCH at the
    // left, PLAY at the right; deck B (setMirrored) the mirror image. 0: the line.
    void setTileGrid(int keyWidth, int keyHeight, int gap);
    // Deck B: PLAY at the left (next to its mixer), the readout at the right end.
    void setMirrored(bool);
    // PLAY reads PAUSE while the deck plays; both keys dimmed while it is empty.
    void showTransport(bool loaded, bool playing);
    void showLamps(const DeckLamps&); // PLAY and CUE, and LOAD's lock
    juce::Slider& fader() { return tempoFader; }

    // What the loop keys show: LOOP lit while a loop runs and dimmed while there is none to end or start, IN lit
    // while a start is marked; all three dimmed while the deck is empty. `shift`: the keys show and do their other job,
    // the beat loop, ÷2 and ×2, and are dimmed where there is nothing for it to do.
    struct LoopShown
    {
        bool loaded = false;
        bool running = false;
        bool inMarked = false;
        bool hasLoop = false;
        bool grid = false;
        bool shift = false;
        int beats = beatloop::defaultBeats; // the beat loop's size
        bool sized = false;                 // the running loop is that long
    };
    void showLoop(const LoopShown&);

    const TempoModel& model() const { return tempoModel; }
    // A new track: 0 %, reported (decided 2026-12-09).
    void startTrack();
    // The settings' (or the other row's) range and KEY; not reported.
    void setRange(tempo::Range);
    void setKeyLock(bool);
    bool keyLocked() const { return keyLock.getToggleState(); }

    // What the readout reads: the deck's grid (none: "--").
    void setGridBpm(std::optional<double>);

    // SYNC and MASTER as the window has them. `syncWhy`: why SYNC cannot be pressed (empty: it can).
    // `follows`: the deck it follows (0 = A) while synced and following, and the tempo it plays then.
    struct SyncShown
    {
        juce::String syncWhy;
        juce::String masterWhy;
        bool synced = false;
        bool master = false;
        std::optional<int> follows;
        double playedRatio = 1.0;
    };
    void showSync(const SyncShown&);
    // A synced deck released: it keeps the tempo it has, the fader takes it (not reported: it plays already).
    void takeRatio(double);

    // The readout's two lines: painted in the line, the deck's title shows them over the tiles.
    juce::String bpmReadout() const;
    juce::String percentReadout() const;
    juce::Rectangle<int> readoutArea() const { return readout; } // empty in tiles
    // The readout's letters: the BPM line's (true) or the percentage's.
    juce::Font readoutFont(bool bpmLine) const;

    // The fader moved, RESET, or a new track: the tempo to play.
    std::function<void(double ratio)> onTempo;
    std::function<void(bool on)> onKeyLock;
    std::function<void(tempo::Range)> onRange;
    std::function<void()> onSync;
    std::function<void()> onMaster;
    std::function<void()> onPlay;
    std::function<void(bool down)> onCue; // held it previews: its press and its release
    // Its press and its release, whatever ends it; greyed under the finger it is let go of.
    std::function<void(pitchbend::Direction, bool down)> onBend;
    // LOAD (a tile's last key): the library's highlighted track onto this deck.
    std::function<void()> onLoad;
    // LOOP, IN, OUT: what they do to the deck is the window's.
    std::function<void()> onLoop, onLoopIn, onLoopOut;
    std::function<void(int beats)> onLoopSize;

    void paint(juce::Graphics&) override;
    void resized() override;
    void visibilityChanged() override
    {
        for (auto* edges : {&cueEdges, &slowerEdges, &fasterEdges})
            edges->check();
    }

private:
    class KeyLook;
    void faderMoved();
    void showModel();
    bool following() const { return shown.synced && shown.follows.has_value(); }
    void enableBends();
    float keyWidth(const juce::TextButton&, const juce::String& word, const juce::Font&) const;
    float readoutWidth() const;
    int keyLineHeight() const;

    int deck;
    TempoModel tempoModel;
    std::optional<double> gridBpm;
    SyncShown shown;
    bool hasTrack = false;
    int loopBeats = beatloop::defaultBeats;
    bool mirrored = false;
    std::unique_ptr<KeyLook> keyLook; // before the keys that use it: it goes last
    std::unique_ptr<desk::KnobLook> potLook;
    juce::TextButton play{"PLAY"}, cue{"CUE"}, sync{"SYNC"}, master{"MASTER"}, keyLock{"KEY"}, range, reset{"RESET"},
        load{"LOAD"}, loop{"LOOP"}, loopIn{"IN"}, loopOut{"OUT"}, loopSize,
        slower{juce::String::fromUTF8("\xe2\x88\x92")}, faster{"+"};
    PressEdges cueEdges{cue}, slowerEdges{slower}, fasterEdges{faster};
    int tileKeyWidth = 0, tileKeyHeight = 0, tileGap = 0; // 0: the line
    bool tiled() const { return tileKeyWidth > 0; }
    void layoutTiles();
    juce::Rectangle<int> tileArea(bool playTile) const;
    juce::Slider tempoFader;
    juce::Rectangle<int> readout;

    JUCE_DECLARE_NON_COPYABLE(DeckTempoRow)
};

// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "TempoModel.h"

#include <juce_gui_basics/juce_gui_basics.h>

#include <functional>
#include <memory>
#include <optional>

// A deck's tempo row under its 3D event keys (PLAY, DECKS; mockup play-tempo-row, 2026-12-09). On its top
// line, left to right: SYNC, MASTER, KEY (key lock), the range key (±8 / ±16 / ±50 %), RESET and the readout
// at the right end (the grid's BPM times the tempo over the percentage). Under them, on a line of its own and
// across the row, the horizontal tempo fader (0 % at the middle, right faster; a double click returns it to
// 0 %). The row holds the fader's TempoModel; the window applies what it reports to the deck's player. While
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
    juce::Slider& fader() { return tempoFader; }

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

    // The readout's two lines, as painted.
    juce::String bpmReadout() const;
    juce::String percentReadout() const;
    juce::Rectangle<int> readoutArea() const { return readout; }
    // The readout's letters: the BPM line's (true) or the percentage's.
    juce::Font readoutFont(bool bpmLine) const;

    // The fader moved, RESET, or a new track: the tempo to play.
    std::function<void(double ratio)> onTempo;
    std::function<void(bool on)> onKeyLock;
    std::function<void(tempo::Range)> onRange;
    std::function<void()> onSync;
    std::function<void()> onMaster;

    void paint(juce::Graphics&) override;
    void resized() override;

private:
    class KeyLook;
    void faderMoved();
    void showModel();
    float keyWidth(const juce::TextButton&, const juce::String& word, const juce::Font&) const;
    float readoutWidth() const;
    int keyLineHeight() const;

    int deck;
    TempoModel tempoModel;
    std::optional<double> gridBpm;
    SyncShown shown;
    std::unique_ptr<KeyLook> keyLook; // before the keys that use it: it goes last
    juce::TextButton sync{"SYNC"}, master{"MASTER"}, keyLock{"KEY"}, range, reset{"RESET"};
    juce::Slider tempoFader;
    juce::Rectangle<int> readout;

    JUCE_DECLARE_NON_COPYABLE(DeckTempoRow)
};

// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <AutoDjList.h>
#include <AutoDjRunner.h>

#include <juce_core/juce_core.h>

#include <array>
#include <optional>
#include <string>
#include <vector>

// What the Auto-DJ asks of the window: its two decks, its library list and its status line. A track is named by its
// file's full path. Message thread.
class AutoDjHost
{
public:
    virtual ~AutoDjHost() = default;

    // The deck now, without its stems' gates (`bus` is not read). `loaded` once it can play (decoded).
    virtual AutoDj::DeckView deckView(int deck) const = 0;
    virtual std::string trackOn(int deck) const = 0; // empty: none
    virtual bool playsOriginal(int deck) const = 0;  // one track instead of the stems
    virtual int loadsDone(int deck) const = 0;       // counts every set the deck took, whoever loaded it
    virtual bool hasUnsavedEdits(int deck) const = 0;
    virtual bool djLoads() const = 0; // a load a person asked for is running

    // The tracks with stems of the library's shown list, top to bottom.
    virtual std::vector<std::string> shownTracks() const = 0;

    // Onto the deck, without selecting it, asking anything or playing. A running one is replaced.
    virtual void load(int deck, const std::string& track) = 0;
    virtual void cancelLoad() = 0;
    virtual bool loadRuns() const = 0;
    // Why the deck did not take the last load, told once; none: it took it, runs, or was cancelled.
    virtual std::optional<juce::String> takeLoadError() = 0;

    virtual void holdBack(int deck, int stem, bool silent) = 0; // the stem's gate, not the DJ's mute
    virtual void mute(int deck, int stem) = 0;                  // the DJ's mute
    virtual void levelToUnity(int deck) = 0;
    virtual void setSynced(int deck, bool on) = 0;
    virtual void start(int deck, double seconds) = 0;
    virtual void stop(int deck) = 0;

    virtual void say(const juce::String&) = 0; // the status line
};

// The Auto-DJ of A3 Tunes: a3-deck's rule and runner on the window's two decks, playing the library list as it is
// shown now (AutoDjList), from the track that plays or the row the DJ picked. Beyond the runner:
//
//   - The list is followed live. While a track waits on the other deck and another one becomes the next (a pick, a
//     search), that one is loaded instead, once the choice stands for a second.
//   - A stem is let through or held back at a gate of its own; the DJ's mutes, solos and faders are never written
//     while it is on. Switched off, a playing deck keeps what it sounds like: its held stems become ordinary mutes
//     the DJ sees; no gate stays closed.
//   - A deck of the mix that the DJ pauses holds everything until it plays again.
//   - A deck with unsaved edits is waited for; a track the deck refuses is skipped; after a round of the list with
//     nothing but refusals it switches off.
//   - The DJ's own load onto the waiting deck is the next track.
class TunesAutoDj : private DeckSet
{
public:
    static constexpr int numDecks = 2;
    static constexpr int numStems = AutoDj::numStems;

    explicit TunesAutoDj(AutoDjHost& window) : host(window) {}

    // `picked`: the list's selected row, played next (first, when nothing plays).
    struct Pick
    {
        std::string track;
        int occurrence = 0; // which of the shown rows with this track
    };
    void setEnabled(bool on, const std::optional<Pick>& picked = {});
    bool isEnabled() const { return runner.isEnabled(); }

    void setMode(AutoDjList::Mode);
    AutoDjList::Mode mode() const { return list.mode(); }
    int playingDeck() const { return runner.playingDeck(); } // the outgoing one during a mix

    // The library's shown rows changed; the list is asked for at the next tick.
    void listChanged() { listIsOld = true; }
    void pick(const Pick&);

    // MIX NOW: the next track (Shown::next) at the next downbeat, or once it is loaded; after a loop of the playing deck.
    // False and nothing happens when canMixNow is: off, a mix runs, nothing plays, it holds, or there is no next track.
    bool canMixNow() const;
    bool mixNow();
    // The playing deck's < and >: the track above or below it in the list becomes the next one and is mixed now. With
    // REPEAT ONE > moves on in the list. Not when it would be loaded over unsaved edits.
    enum class Beside
    {
        previous,
        next
    };
    bool canMixTo(Beside) const;
    bool mixTo(Beside);

    // At 60 Hz, after SYNC's step.
    void tick();

    // What the library's strip and rows show.
    struct Shown
    {
        bool on = false;
        AutoDjList::Mode mode = AutoDjList::Mode::repeatAll;
        std::optional<int> mixPercent;        // while it mixes
        juce::String notice;                  // why it does not go on now
        std::string next;                     // empty: none
        int nextOccurrence = 0;
        bool canMixNow = false, mixNowArmed = false; // armed: from MIX NOW until its mix starts
        bool operator==(const Shown&) const;
    };
    Shown shown() const;

private:
    // DeckSet, for the runner.
    std::vector<int> decks() const override { return {0, 1}; }
    bool mayTake(int deck) const override;
    AutoDj::DeckView view(int deck) const override;
    Load load(int deck, AutoDj::Pick) override;
    int loadGeneration(int deck) const override;
    bool loading(int deck) const override;
    void switchStems(const std::vector<StemSwitch>&) override;
    void levelToUnity(int deck) override;
    void follow(int deck, std::optional<int> leader) override;
    void start(int deck, double seconds) override;
    void stop(int deck) override;

    struct Deck
    {
        std::array<bool, numStems> held{};
        std::string asked;  // the track the last load was for; empty: refused, or none
        int loadsSeen = 0;  // of the host's
        int generation = 0; // those that can play
        bool djs = false;   // the DJ loaded what is on it
    };

    bool aTrackWaits() const;
    bool theDjsTrackWaits() const;
    bool anotherTrackIsNext() const;
    std::optional<Pick> beside(Beside) const;
    void readLoads();
    void skipRefused(const juce::String& why);
    std::optional<int> pausedDeck() const;
    void replaceWaitingTrack();
    void applyGates();
    bool isSilenced(int deck, int stem) const;
    void openGates();
    void switchOff(const juce::String& why);
    void setNotice(const juce::String&);
    void takeList();

    AutoDjHost& host;
    AutoDjRunner runner{*this};
    AutoDjList list;
    std::array<Deck, numDecks> onDeck;
    bool listIsOld = false, listIsEmpty = false; // empty: a track was wanted and there is none
    int listLength = 0;
    int loadingDeck = 0; // the last load's
    std::string candidate; // another next track than the waiting one, and for how many ticks
    int candidateTicks = 0;
    int refusedInARow = 0;
    juce::String notice;
};

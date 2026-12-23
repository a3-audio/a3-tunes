// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "DeckEngine.h"
#include "DeckTransport.h"
#include "LoadedTrack.h"
#include "StripModel.h"

#include <juce_events/juce_events.h>

#include <array>
#include <atomic>
#include <functional>
#include <memory>
#include <thread>

// The open tracks and what plays them: the two decks (DeckEngine), each holding one track, and
// the transport on the selected one. Opening reads the file and computes a missing waveform in
// memory on a worker thread; the result reaches the message thread by callAsync, where the deck
// the file was opened for loads it (DeckSets: the stems, or the original) and decodes it in the
// background. Opening another file into the same deck cancels a load; a cancelled job never
// reports. A mode switch while the decks play through a device changes the deck's set at the frame
// that plays, crossfaded (DeckEngine::switchSet): no gap, no reload. Without a device it reloads
// the deck at the same position. Destroying the session cancels and joins. All public calls are for the message thread.
class EditorSession
{
public:
    using Done = std::function<void(const juce::String& error)>; // empty error: done

    // The decks' analysis cache (DeckEngine); none: a temporary one.
    explicit EditorSession(const juce::File& analysisCacheFile = {});
    ~EditorSession();

    // Into the selected deck, or into `deck`.
    void open(const juce::File&, Done);
    // `stillWanted` (optional) is asked right before the deck takes the set: false, and the deck keeps what it has and
    // `Done` is not called.
    void openInto(int deck, const juce::File&, Done, std::function<bool()> stillWanted = {});
    // The Auto-DJ's load: the stems (of a track that has any), whatever mode the user chose, which stays theirs for
    // the next track. Any other load cancels it. `stillWanted` is asked right before the deck takes the set (it may
    // have unsaved edits by then): false, and the load counts as cancelled.
    void openStemsInto(int deck, const juce::File&, std::function<bool()> stillWanted, Done);
    void cancel();
    void cancelStemsLoad();
    bool loading() const { return jobKind != JobKind::none; }
    bool loadingStems() const { return jobKind == JobKind::stemsLoad; }

    // The mode the user chose, for the selected deck's track: a track without stems (an
    // original-only one) is always in original mode; the choice is kept for the next track.
    StripMode mode() const { return modeFor(transport().selected()); }
    StripMode modeFor(int deck) const;
    StripMode playingMode() const { return slots[(size_t)transport().selected()].activeMode; }
    void setMode(StripMode, Done = {});

    DeckEngine& decks() { return engine; }
    DeckTransport& transport() { return deckTransport; }
    const DeckTransport& transport() const { return deckTransport; }
    // The selected deck's track, or a deck's.
    std::shared_ptr<const LoadedTrack> track() const { return trackOf(transport().selected()); }
    std::shared_ptr<const LoadedTrack> trackOf(int deck) const { return slots[(size_t)deck].track; }
    // The deck's track as its file now holds it (after a save of its fields or grid): taken only for the file the
    // deck holds; the deck plays on, nothing is loaded again.
    bool updateTrack(int deck, std::shared_ptr<const LoadedTrack>);

    // What the worker is doing, for the status line.
    std::function<void(const juce::String&)> onProgress;
    // A deck took a new set for the track it already held (a mode switch): its own events went to
    // its motion with the load, so the window publishes the edited ones again.
    std::function<void(int deck)> onDeckReloaded;

private:
    enum class JobKind
    {
        none,
        load,
        stemsLoad // openStemsInto's
    };

    struct Slot
    {
        std::shared_ptr<const LoadedTrack> track;
        StripMode activeMode = StripMode::stems;
        bool ownMode = false; // openStemsInto's: activeMode is its mode, not the user's choice
    };
    struct Request
    {
        int deck = 0;
        juce::File file;
        std::function<bool()> stillWanted;
        Done done;
    };

    struct Job;
    using Post = std::function<void(std::function<void(EditorSession&)>)>;

    void load(JobKind, Request);
    void start(JobKind, std::function<void(const std::atomic<bool>& cancel, const Post& post)> work);
    void stopJob();
    juce::String loadDeck(int deck, const std::shared_ptr<const LoadedTrack>&, StripMode);

    DeckEngine engine;
    DeckTransport deckTransport{engine};
    std::array<Slot, DeckEngine::decks> slots;
    StripMode requestedMode = StripMode::stems;
    std::unique_ptr<Job> job;
    JobKind jobKind = JobKind::none;
    int generation = 0;
    Done pendingModeDone; // a mode chosen while loading reports once the load applied it

    JUCE_DECLARE_WEAK_REFERENCEABLE(EditorSession)
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(EditorSession)
};

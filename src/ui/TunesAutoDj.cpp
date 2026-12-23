// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "TunesAutoDj.h"

#include <StemHandover.h>

#include <algorithm>
#include <utility>

namespace
{
constexpr int settledTicks = AutoDjRunner::retryTicks; // a new choice stands for a second before it is loaded
constexpr double endMargin = 0.05;                     // seconds: a deck standing this near its end has ended

juce::String deckName(int deck)
{
    return "deck " + juce::String::charToString((juce::juce_wchar)('A' + deck));
}

juce::String nameOf(const std::string& track)
{
    return juce::File(juce::String::fromUTF8(track.c_str())).getFileNameWithoutExtension();
}
} // namespace

bool TunesAutoDj::Shown::operator==(const Shown& other) const
{
    return on == other.on && mode == other.mode && mixPercent == other.mixPercent && notice == other.notice
           && next == other.next && nextOccurrence == other.nextOccurrence && canMixNow == other.canMixNow
           && mixNowArmed == other.mixNowArmed;
}

// ---- on, off and the list -------------------------------------------------------------------------------------------

void TunesAutoDj::setEnabled(bool on, const std::optional<Pick>& picked)
{
    if (on == isEnabled())
        return;
    if (!on)
        return switchOff("Auto-DJ off");

    onDeck = {};
    std::optional<std::string> playing;
    for (int d = numDecks; --d >= 0;)
    {
        onDeck[(size_t)d].loadsSeen = host.loadsDone(d);
        if (host.deckView(d).playing)
            playing = host.trackOn(d);
    }
    // The mode last: a shuffled order starts with the track that plays.
    const auto mode = list.mode();
    list = AutoDjList();
    takeList();
    list.setCurrent(playing);
    list.setMode(mode);
    if (picked)
        list.notifyPicked(picked->track, picked->occurrence);
    candidate.clear();
    refusedInARow = 0;
    listIsEmpty = false;
    notice.clear();
    runner.setEnabled(true);
    host.say("Auto-DJ on: it plays the shown list (" + juce::String(listLength) + " tracks with stems)");
}

void TunesAutoDj::switchOff(const juce::String& why)
{
    host.cancelLoad();
    runner.setEnabled(false);
    openGates();
    notice.clear();
    host.say(why);
}

void TunesAutoDj::takeList()
{
    auto shown = host.shownTracks();
    listLength = (int)shown.size();
    list.setList(std::move(shown));
    listIsOld = false;
}

void TunesAutoDj::setMode(AutoDjList::Mode mode)
{
    list.setMode(mode);
}

void TunesAutoDj::pick(const Pick& picked)
{
    if (!isEnabled())
        return;
    if (listIsOld)
        takeList();
    if (!list.notifyPicked(picked.track, picked.occurrence))
        return host.say("Auto-DJ: " + nameOf(picked.track) + " has no stems, it is left out");
    for (auto& deck : onDeck)
        deck.djs = false; // the row is the later choice
}

// ---- MIX NOW --------------------------------------------------------------------------------------------------------

bool TunesAutoDj::canMixNow() const
{
    if (!runner.canMixNow() || runner.waitsForDeck() || !host.deckView(runner.playingDeck()).playing)
        return false;
    if (runner.phase() == AutoDj::Phase::ready)
        return true; // the track is there
    return !host.hasUnsavedEdits(1 - runner.playingDeck()) && (host.loadRuns() || theDjsTrackWaits() || list.peekNext());
}

bool TunesAutoDj::mixNow()
{
    if (!canMixNow())
        return false;
    if (listIsOld)
        takeList();
    runner.requestMixNowWaiting();
    const auto replaced = anotherTrackIsNext(); // just picked: not after its second
    if (replaced)
        runner.nextChanged();
    const auto isThere = runner.phase() == AutoDj::Phase::ready && !replaced;
    // One with unsaved edits is mixed though another is next.
    host.say("Auto-DJ mixes "
             + (isThere ? nameOf(host.trackOn(1 - runner.playingDeck())) + " at the next downbeat"
                        : nameOf(shown().next) + " as soon as it is loaded"));
    return true;
}

// Of the list; > with a track of the DJ's waiting: that one.
std::optional<TunesAutoDj::Pick> TunesAutoDj::beside(Beside which) const
{
    using Step = AutoDjList::Step;
    if (which == Beside::next && theDjsTrackWaits())
        return Pick{host.trackOn(1 - runner.playingDeck())};
    const auto track = which == Beside::next ? list.peekNext(Step::skipped) : list.peekPrevious();
    if (!track)
        return std::nullopt;
    const auto row = which == Beside::next ? list.peekNextOccurrence(Step::skipped) : list.peekPreviousOccurrence();
    return Pick{*track, row.value_or(0)};
}

bool TunesAutoDj::canMixTo(Beside which) const
{
    const auto wanted = canMixNow() ? beside(which) : std::nullopt;
    if (!wanted)
        return false;
    const auto idle = 1 - runner.playingDeck();
    return !host.hasUnsavedEdits(idle) || host.trackOn(idle) == wanted->track;
}

bool TunesAutoDj::mixTo(Beside which)
{
    if (listIsOld)
        takeList();
    if (!canMixTo(which))
        return false;
    if (which == Beside::previous || !theDjsTrackWaits())
        pick(*beside(which));
    return mixNow();
}

TunesAutoDj::Shown TunesAutoDj::shown() const
{
    Shown out;
    out.on = isEnabled();
    out.mode = list.mode();
    if (!out.on)
        return out;
    if (runner.phase() == AutoDj::Phase::mixing)
        out.mixPercent = juce::roundToInt(runner.mixProgress() * 100.0);
    out.canMixNow = canMixNow();
    out.mixNowArmed = runner.mixNowRequested();
    out.notice = notice;
    if (theDjsTrackWaits())
        out.next = host.trackOn(1 - runner.playingDeck());
    else
    {
        out.next = list.peekNext().value_or(std::string());
        out.nextOccurrence = list.peekNextOccurrence().value_or(0);
    }
    return out;
}

// ---- the tick -------------------------------------------------------------------------------------------------------

void TunesAutoDj::tick()
{
    if (!isEnabled())
        return;
    readLoads();
    if (!isEnabled())
        return; // nothing but refusals
    if (host.djLoads() && runner.phase() != AutoDj::Phase::mixing)
        return; // it may be the next track, or the playing one
    if (const auto paused = pausedDeck())
        return setNotice("Auto-DJ holds: " + deckName(*paused) + " is paused");

    if (listIsOld)
        takeList();
    replaceWaitingTrack();
    runner.tick();
    applyGates();

    const auto blockedBy = runner.waitsForDeck();
    const auto playing = runner.playingDeck();
    const auto afterALoop = runner.mixNowRequested() && host.deckView(playing).looping;
    setNotice(blockedBy     ? "Auto-DJ waits for " + deckName(*blockedBy) + ": unsaved edits"
              : listIsEmpty ? juce::String("Auto-DJ waits: no track with stems in the list")
              : afterALoop  ? "Auto-DJ mixes after the loop on " + deckName(playing)
                            : juce::String());
}

// A track is on the other deck, or on its way there, for the next mix (not the very first one).
bool TunesAutoDj::aTrackWaits() const
{
    const auto phase = runner.phase();
    return phase == AutoDj::Phase::preparing || (phase == AutoDj::Phase::ready && runner.mixProgress() >= 0.0);
}

bool TunesAutoDj::theDjsTrackWaits() const
{
    return aTrackWaits() && onDeck[(size_t)(1 - runner.playingDeck())].djs;
}

// A waiting track the DJ has edited stays: it cannot be loaded over, and waiting for that would end in silence.
bool TunesAutoDj::anotherTrackIsNext() const
{
    const auto idle = 1 - runner.playingDeck();
    const auto& asked = onDeck[(size_t)idle].asked;
    const auto next = list.peekNext();
    return aTrackWaits() && !theDjsTrackWaits() && !host.hasUnsavedEdits(idle) && !asked.empty() && next && *next != asked;
}

// A load counts once the track can play, whoever loaded it.
void TunesAutoDj::readLoads()
{
    if (const auto why = host.takeLoadError())
        skipRefused(*why);
    for (int d = 0; d < numDecks; ++d)
    {
        auto& deck = onDeck[(size_t)d];
        const auto done = host.loadsDone(d);
        if (done == deck.loadsSeen || !host.deckView(d).loaded)
            continue;
        deck.loadsSeen = done;
        ++deck.generation;
        if (host.trackOn(d) == deck.asked)
        {
            refusedInARow = 0;
            host.say("Auto-DJ has " + nameOf(deck.asked) + " ready on " + deckName(d)); // over the load's own reports
        }
        else if (aTrackWaits() && d != runner.playingDeck())
        {
            deck.djs = true;
            deck.asked = host.trackOn(d); // what the Auto-DJ had there is gone
        }
    }
}

void TunesAutoDj::skipRefused(const juce::String& why)
{
    auto& asked = onDeck[(size_t)loadingDeck].asked;
    const auto refused = std::exchange(asked, std::string());
    host.say("Auto-DJ skipped " + nameOf(refused) + ": " + why);
    if (list.peekNext() == refused)
        list.next(AutoDjList::Step::skipped);
    if (++refusedInARow >= std::max(1, listLength))
        switchOff("Auto-DJ off: no track of the list can be loaded (" + nameOf(refused) + ": " + why + ")");
}

// A deck of the mix that stands before its end: the DJ's PAUSE, or a track of theirs not started yet.
std::optional<int> TunesAutoDj::pausedDeck() const
{
    const auto phase = runner.phase();
    const auto firstTrack = phase == AutoDj::Phase::ready && runner.mixProgress() < 0.0;
    if (phase == AutoDj::Phase::off || phase == AutoDj::Phase::starting || firstTrack)
        return std::nullopt;
    const auto paused = [this](int deck) {
        const auto now = host.deckView(deck);
        const auto ended = now.loaded && now.position >= now.length - endMargin;
        return !host.trackOn(deck).empty() && !now.playing && !ended;
    };
    const auto playing = runner.playingDeck();
    if (paused(playing))
        return playing;
    if (phase == AutoDj::Phase::mixing && paused(1 - playing))
        return 1 - playing;
    return std::nullopt;
}

// Not at once: the DJ walks through the rows, a search is typed letter by letter.
void TunesAutoDj::replaceWaitingTrack()
{
    const auto next = list.peekNext();
    if (!anotherTrackIsNext())
    {
        candidate.clear();
        return;
    }
    if (*next != candidate)
    {
        candidate = *next;
        candidateTicks = 0;
    }
    if (++candidateTicks < settledTicks)
        return;
    candidate.clear();
    runner.nextChanged();
}

void TunesAutoDj::setNotice(const juce::String& now)
{
    if (now == notice)
        return;
    notice = now;
    host.say(now.isNotEmpty() ? now : juce::String("Auto-DJ goes on"));
}

// ---- DeckSet, for the runner ---------------------------------------------------------------------------------------

bool TunesAutoDj::mayTake(int deck) const
{
    return !host.hasUnsavedEdits(deck);
}

AutoDj::DeckView TunesAutoDj::view(int deck) const
{
    auto now = host.deckView(deck);
    for (int stem = 0; stem < numStems; ++stem)
        now.bus[(size_t)stem] = onDeck[(size_t)deck].held[(size_t)stem] ? AutoDj::offBus : stem;
    return now;
}

DeckSet::Load TunesAutoDj::load(int deck, AutoDj::Pick wanted)
{
    auto& on = onDeck[(size_t)deck];
    if (on.djs)
    {
        ++on.generation; // the DJ's track is there already
        return Load::started;
    }
    const auto next = wanted == AutoDj::Pick::previous ? list.peekPrevious()
                                                       : list.peekNext(wanted == AutoDj::Pick::next ? AutoDjList::Step::skipped
                                                                                                    : AutoDjList::Step::ended);
    listIsEmpty = !next;
    if (!next)
        return Load::refused;
    on.asked = *next;
    loadingDeck = deck;
    host.say("Auto-DJ loads " + nameOf(*next) + " onto " + deckName(deck));
    host.load(deck, *next);
    return Load::started;
}

int TunesAutoDj::loadGeneration(int deck) const
{
    return onDeck[(size_t)deck].generation;
}

bool TunesAutoDj::loading(int deck) const
{
    return host.loadRuns() || host.loadsDone(deck) != onDeck[(size_t)deck].loadsSeen;
}

void TunesAutoDj::switchStems(const std::vector<StemSwitch>& switches)
{
    for (const auto& s : switches)
        onDeck[(size_t)s.deck].held[(size_t)s.stem] = !s.through;
    applyGates();
}

void TunesAutoDj::levelToUnity(int deck)
{
    host.levelToUnity(deck);
}

void TunesAutoDj::follow(int deck, std::optional<int> leader)
{
    host.setSynced(deck, leader.has_value()); // with two decks the leader is the other one
}

void TunesAutoDj::start(int deck, double seconds)
{
    const auto track = host.trackOn(deck);
    host.start(deck, seconds);
    if (list.peekNext() == track)
        list.next();
    else
        list.setCurrent(track);
    onDeck[(size_t)deck].djs = false;
    host.say("Auto-DJ plays " + nameOf(track) + " on " + deckName(deck));
}

void TunesAutoDj::stop(int deck)
{
    host.stop(deck);
}

// ---- the gates -----------------------------------------------------------------------------------------------------

// An original is one track: it is held back with the last stem of the handover, the vocals.
bool TunesAutoDj::isSilenced(int deck, int stem) const
{
    const auto& held = onDeck[(size_t)deck].held;
    return host.playsOriginal(deck) ? held[(size_t)StemHandover::vocals] : held[(size_t)stem];
}

void TunesAutoDj::applyGates()
{
    for (int d = 0; d < numDecks; ++d)
        for (int s = 0; s < numStems; ++s)
            host.holdBack(d, s, isSilenced(d, s));
}

// No gate stays closed. A playing deck keeps what it sounds like: its held stems become the DJ's mutes.
void TunesAutoDj::openGates()
{
    for (int d = 0; d < numDecks; ++d)
    {
        const auto playing = host.deckView(d).playing;
        for (int s = 0; s < numStems; ++s)
        {
            if (playing && isSilenced(d, s))
                host.mute(d, s);
            host.holdBack(d, s, false);
        }
        onDeck[(size_t)d].held = {};
    }
}

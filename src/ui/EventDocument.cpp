// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "EventDocument.h"

#include <a3t/Model.h>

#include <algorithm>
#include <cmath>

namespace
{
constexpr int unknownSlot = 3; // a3t::EventList::slotKind of an unknown event: never occupied

// a3t::EventList's order (Events.cpp keeps its comparator private): beat, stem, position before
// shot before width.
bool sortsBefore(const a3t::Event& a, const a3t::Event& b)
{
    if (a.beat != b.beat)
        return a.beat < b.beat;
    if (a.stem != b.stem)
        return a.stem < b.stem;
    return a3t::EventList::slotKind(a) < a3t::EventList::slotKind(b);
}

bool sameSlot(const a3t::Event& a, const a3t::Event& b)
{
    const auto kind = a3t::EventList::slotKind(a);
    return kind != unknownSlot && a.stem == b.stem && a.beat == b.beat && kind == a3t::EventList::slotKind(b);
}

EventDocument::Change inverseOf(const EventDocument::Change& change)
{
    return {change.after, change.before, change.toIndex, change.fromIndex};
}

size_t pathPoints(const a3t::Event& e)
{
    return e.path.size() + e.widthPath.size();
}

juce::String problemWithShot(const a3t::Event& e)
{
    // a3t's sets are motionlite's (validLength, validSpeed): what StemDeck's keys can reach.
    if (a3t::validBars(e.bars) != e.bars)
        return "a shot is 1/4, 1/2, 1, 2, 4 or 8 bars long";
    if (a3t::validSpeed(e.speed) != e.speed)
        return "a shot's tempo is x1/4, x1/2, x1, x2 or x4";
    return {};
}

juce::String problemWithStart(const a3t::Event& e)
{
    if (!std::isfinite(e.azimuth) || !std::isfinite(e.elevation))
        return "the start direction must be finite";
    if (std::abs(e.elevation) > 90.0)
        return "the elevation is within -90 and 90 degrees";
    return {};
}
} // namespace

EventDocument::EventDocument(std::vector<a3t::Event> sortedEvents) : list(std::move(sortedEvents))
{
}

int EventDocument::select(int index)
{
    selection = index >= 0 && index < (int)list.size() ? index : -1;
    return selection;
}

juce::String EventDocument::problemWith(const a3t::Event& event, int ignoreIndex) const
{
    if (event.stem < 0 || event.stem >= a3t::numStems)
        return "a deck has stems 1 to " + juce::String(a3t::numStems);
    if (!std::isfinite(event.beat))
        return "the beat must be finite";
    if (event.type == a3t::EventType::shot)
        if (const auto problem = problemWithShot(event); problem.isNotEmpty())
            return problem;
    if (event.type == a3t::EventType::setpos)
        if (const auto problem = problemWithStart(event); problem.isNotEmpty())
            return problem;

    a3t::A3tData alone;
    alone.events = {event};
    if (const auto problem = a3t::checkEventPaths(alone); problem.isNotEmpty())
        return problem.fromFirstOccurrenceOf(": ", false, false);

    const auto replacing = ignoreIndex >= 0 && ignoreIndex < (int)list.size();
    if (!replacing && (int)list.size() >= a3t::maxEvents)
        return "a track holds at most " + juce::String(a3t::maxEvents) + " events";
    size_t points = pathPoints(event);
    for (int i = 0; i < (int)list.size(); ++i)
    {
        if (i == ignoreIndex)
            continue;
        if (sameSlot(list[(size_t)i], event))
            return "this stem already has an event of that kind on that beat";
        points += pathPoints(list[(size_t)i]);
    }
    if (points > (size_t)a3t::maxPathPointsPerFile)
        return "a track holds at most " + juce::String(a3t::maxPathPointsPerFile) + " path points";
    return {};
}

int EventDocument::sortedPosition(const a3t::Event& event) const
{
    return (int)(std::upper_bound(list.begin(), list.end(), event, sortsBefore) - list.begin());
}

// Changes are replayed exactly: an erase takes fromIndex out, an insert puts the event at toIndex.
void EventDocument::apply(const Change& change)
{
    const auto selectedBefore = selection;
    if (change.before)
        list.erase(list.begin() + change.fromIndex);
    if (change.after)
        list.insert(list.begin() + change.toIndex, *change.after);

    if (change.before && selectedBefore == change.fromIndex)
        selection = change.after ? change.toIndex : -1;
    else if (selectedBefore >= 0)
    {
        auto moved = selectedBefore;
        if (change.before && change.fromIndex < moved)
            --moved;
        if (change.after && change.toIndex <= moved)
            ++moved;
        selection = moved;
    }
}

void EventDocument::record(const Change& change)
{
    history.erase(history.begin() + (std::ptrdiff_t)position, history.end());
    if (groupDepth > 0 && groupHasStep)
    {
        history.back().changes.push_back(change);
        return;
    }
    history.push_back({{change}, state, nextState++});
    state = history.back().stateAfter;
    groupHasStep = groupDepth > 0;
    if ((int)history.size() > historyCap)
        history.pop_front();
    position = history.size();
}

void EventDocument::selectResultOf(const Change& change)
{
    if (change.after)
        selection = change.toIndex;
}

bool EventDocument::undo()
{
    if (!canUndo())
        return false;
    const auto& step = history[--position];
    for (auto it = step.changes.rbegin(); it != step.changes.rend(); ++it)
        apply(inverseOf(*it));
    selectResultOf(inverseOf(step.changes.front()));
    state = step.stateBefore;
    return true;
}

bool EventDocument::redo()
{
    if (!canRedo())
        return false;
    const auto& step = history[position++];
    for (const auto& change : step.changes)
        apply(change);
    selectResultOf(step.changes.back());
    state = step.stateAfter;
    return true;
}

void EventDocument::beginGroup()
{
    if (groupDepth++ == 0)
        groupHasStep = false;
}

void EventDocument::endGroup()
{
    if (groupDepth > 0 && --groupDepth == 0)
        groupHasStep = false;
}

EventDocument::Edit EventDocument::insertEvent(a3t::Event event)
{
    Edit edit;
    edit.error = problemWith(event);
    if (!edit.ok())
        return edit;
    edit.change.toIndex = sortedPosition(event);
    edit.change.after = std::move(event);
    apply(edit.change);
    record(edit.change);
    edit.index = edit.change.toIndex;
    return edit;
}

EventDocument::Edit EventDocument::eraseEvent(int index)
{
    Edit edit;
    if (index < 0 || index >= (int)list.size())
    {
        edit.error = "no such event";
        return edit;
    }
    edit.change.before = list[(size_t)index];
    edit.change.fromIndex = index;
    apply(edit.change);
    record(edit.change);
    return edit;
}

EventDocument::Edit EventDocument::replaceEvent(int index, a3t::Event event)
{
    Edit edit;
    if (index < 0 || index >= (int)list.size())
    {
        edit.error = "no such event";
        return edit;
    }
    edit.error = problemWith(event, index);
    if (!edit.ok())
        return edit;
    edit.change.before = list[(size_t)index];
    edit.change.fromIndex = index;
    // Where it lands once taken out: the position in the list without it.
    auto without = list;
    without.erase(without.begin() + index);
    edit.change.toIndex = (int)(std::upper_bound(without.begin(), without.end(), event, sortsBefore) - without.begin());
    edit.change.after = std::move(event);
    apply(edit.change);
    record(edit.change);
    edit.index = edit.change.toIndex;
    return edit;
}

bool EventDocument::dirty() const
{
    return state != savedState;
}

void EventDocument::markSaved()
{
    savedState = state;
}

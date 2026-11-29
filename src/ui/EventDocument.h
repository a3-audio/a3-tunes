// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
// The events of the open track while they are edited: no window, no file. Every edit is checked
// against what the format and StemDeck accept and refused whole (nothing changes) when it fails.
#pragma once

#include <a3t/Events.h>

#include <optional>
#include <vector>

class EventDocument
{
public:
    // One edit as it happened: the event before (none for an insert) at `fromIndex`, and after
    // (none for an erase) at `toIndex`.
    struct Change
    {
        std::optional<a3t::Event> before, after;
        int fromIndex = -1, toIndex = -1;
    };

    struct Edit
    {
        juce::String error; // why it was refused; empty when done
        int index = -1;     // where the event now is; -1 after an erase or a refusal
        Change change;

        bool ok() const { return error.isEmpty(); }
    };

    // `events` sorted as a3t::EventList sorts them (as the reader gives them).
    explicit EventDocument(std::vector<a3t::Event> sortedEvents);

    const std::vector<a3t::Event>& events() const { return list; }

    // -1, or an index outside the list, selects nothing. Returns what is selected.
    int select(int index);
    int selected() const { return selection; }

    Edit insertEvent(a3t::Event);
    Edit eraseEvent(int index);
    Edit replaceEvent(int index, a3t::Event);

    bool dirty() const;
    void markSaved();

    // Why the format or StemDeck would refuse `event` in this document (beside the event at
    // `ignoreIndex`, the one it replaces); empty when it fits.
    juce::String problemWith(const a3t::Event& event, int ignoreIndex = -1) const;

private:
    void apply(const Change&);
    int sortedPosition(const a3t::Event&) const;

    std::vector<a3t::Event> list;
    int selection = -1;
    long long state = 0, savedState = 0, nextState = 1;
};

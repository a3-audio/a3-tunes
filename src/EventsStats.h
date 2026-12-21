// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <a3t/Events.h>
#include <juce_core/juce_core.h>

#include <iosfwd>
#include <string>
#include <vector>

// `a3tunes events-stats <.a3mkv or folder>...`: how many of the events the rules made the maintainer has marked good
// (the thumbs-up, a3t::Event::good). Counts only, nothing written. An event nobody rated is not counted as bad: the
// share reads "of all of them, this many were approved", so it only becomes a measure as more events get rated.
namespace eventsstats
{
struct Row
{
    std::string kind; // "prepared orbit stem 2": origin, shape, stem (1..4); "prepared (all)" and "hand (all)" sum the shots
    int events = 0;
    int good = 0;

    double share() const { return events > 0 ? (double)good / (double)events : 0.0; }
};

// The shots of `events` by origin, shape and stem, then one total a origin, in a fixed order; kinds without a shot are
// left out. Positions and widths are not rated, so they are not counted.
std::vector<Row> count(const std::vector<a3t::Event>& events);

// Adds `more` into `into` (the same kinds add up).
void add(std::vector<Row>& into, const std::vector<Row>& more);

// The table as printed: a line a kind, "kind  events  good  share".
std::string table(const std::vector<Row>&);

// The command: the events each set plays (its sidecar's, else its own), summed over every set. 0 when every path
// was read; 2 when a path is neither an .a3mkv nor a folder, or a set cannot be read.
int run(const juce::StringArray& paths, std::ostream& out, std::ostream& err);
} // namespace eventsstats

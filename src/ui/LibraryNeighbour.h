// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
// The EDIT page's < and > keys: the track before and after a deck's in the whole library's order (ALL, by path; not
// the view the library list shows). Pure, no window.
#pragma once

#include <juce_core/juce_core.h>

#include <optional>
#include <vector>

namespace libraryneighbour
{
struct Neighbours
{
    std::optional<juce::File> previous, next; // none: at that end of the library (no wrap), or an empty library
};

// `current` not in `ordered` (an empty deck, a track from outside the library): > is the first, < the last.
Neighbours around(const std::vector<juce::File>& ordered, const juce::File& current);
} // namespace libraryneighbour

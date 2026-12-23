// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "LibraryNeighbour.h"

#include <algorithm>

namespace libraryneighbour
{
Neighbours around(const std::vector<juce::File>& ordered, const juce::File& current)
{
    Neighbours out;
    if (ordered.empty())
        return out;
    const auto at = std::find(ordered.begin(), ordered.end(), current);
    if (at == ordered.end())
    {
        out.previous = ordered.back();
        out.next = ordered.front();
        return out;
    }
    if (at != ordered.begin())
        out.previous = *(at - 1);
    if (at + 1 != ordered.end())
        out.next = *(at + 1);
    return out;
}
} // namespace libraryneighbour

// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "DeckSets.h"

namespace
{
juce::String titleOf(const LoadedTrack& track)
{
    const auto& title = track.open.data.track.title;
    return title.isNotEmpty() ? title : track.file.getFileNameWithoutExtension();
}

bool playsStems(const LoadedTrack& track, StripMode mode)
{
    return playableMode(track, mode) == StripMode::stems && !track.originalOnly()
           && track.open.status != a3t::Status::damaged;
}
} // namespace

StripMode playableMode(const LoadedTrack& track, StripMode requested)
{
    if (!track.hasStems())
        return StripMode::original;
    if (!track.hasOriginal())
        return StripMode::stems;
    return requested;
}

StemSet stemSetFor(const LoadedTrack& track, StripMode mode)
{
    StemSet set;
    set.name = titleOf(track);
    set.artist = track.open.data.track.artist;
    const auto& layout = track.open.layout;
    set.lengthSeconds = layout.sampleRate > 0 ? (double)layout.lengthFrames / layout.sampleRate : 0.0;
    if (track.originalOnly())
    {
        set.files[0] = track.file;
        set.stemNames[0] = "Original";
        return set;
    }
    set.a3mkv = true;
    if (!playsStems(track, mode))
    {
        set.a3mkvOriginal = true;
        set.files[0] = track.file;
        set.stemNames[0] = "Original";
        return set;
    }
    for (int slot = 0; slot < StemSet::numStems; ++slot)
    {
        if (!layout.hasStem(slot))
            continue;
        set.files[(size_t)slot] = track.file;
        const auto& label = track.open.data.stems[(size_t)slot].label;
        set.stemNames[(size_t)slot] = label.isNotEmpty() ? label : juce::String(slot + 1);
    }
    return set;
}

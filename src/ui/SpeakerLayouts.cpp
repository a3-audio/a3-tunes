// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "SpeakerLayouts.h"

#include <ZoneFiles.h>

namespace
{
const juce::String playedZone = "main";

SpeakerLayout readLayout(const juce::File& directory, const juce::String& name, bool fromCore)
{
    SpeakerLayout layout{directory, name, fromCore, 0, {}};
    if (const auto design = a3::loadZone(directory, playedZone, layout.problem))
        layout.outputs = (int)a3::zoneChannels(design->layout).size();
    return layout;
}
} // namespace

LayoutPlaces layoutPlacesIn(const juce::File& home)
{
    if (home == juce::File())
        return {};
    return {home.getChildFile(".config/a3/engine/spatial"), juce::File("/usr/share/a3-engine/spatial"),
            home.getChildFile(".config/a3-tunes/layouts")};
}

juce::String SpeakerLayout::describe() const
{
    if (problem.isNotEmpty())
        return name + " (cannot be read: " + problem + ")";
    return name + " (" + juce::String(outputs) + " outputs, " + (fromCore ? "A3 Core" : "A3 Tunes") + ")";
}

std::vector<SpeakerLayout> findSpeakerLayouts(const LayoutPlaces& places)
{
    std::vector<SpeakerLayout> found;
    for (const auto& directory : a3::zoneVariants(places.coreUser, places.coreInstalled))
        found.push_back(readLayout(directory, a3::zoneVariantName(directory, places.coreUser), true));
    // Tunes' own: every folder goes by its variant.json name (the Core's rule for its package's).
    for (const auto& directory : a3::zoneVariants(places.tunes, {}))
        found.push_back(readLayout(directory, a3::zoneVariantName(directory, {}), false));
    return found;
}

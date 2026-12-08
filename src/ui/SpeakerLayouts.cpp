// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "SpeakerLayouts.h"

#include <ZoneFiles.h>

#include <functional>

namespace
{
const juce::String mainZone = "main", boothZone = "booth";

SpeakerLayout readLayout(const juce::File& directory, const juce::String& name, bool fromCore, const juce::String& zone)
{
    SpeakerLayout layout{directory, name, fromCore, 0, {}, zone};
    if (const auto design = a3::loadZone(directory, zone, layout.problem))
        layout.outputs = (int)a3::zoneChannels(design->layout).size();
    return layout;
}

// Core's first, in the Core's order, then Tunes' own by folder name, each read for the zone `zoneOf` names.
std::vector<SpeakerLayout> findLayouts(const LayoutPlaces& places, const std::function<juce::String(const juce::File&)>& zoneOf)
{
    std::vector<SpeakerLayout> found;
    for (const auto& directory : a3::zoneVariants(places.coreUser, places.coreInstalled))
        found.push_back(readLayout(directory, a3::zoneVariantName(directory, places.coreUser), true, zoneOf(directory)));
    // Tunes' own: every folder goes by its variant.json name (the Core's rule for its package's).
    for (const auto& directory : a3::zoneVariants(places.tunes, {}))
        found.push_back(readLayout(directory, a3::zoneVariantName(directory, {}), false, zoneOf(directory)));
    return found;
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
    return name + " (" + juce::String(outputs) + " outputs, " + (fromCore ? "A3 Core" : "A3 Tunes")
           + (zone == boothZone ? ", its booth zone" : "") + ")";
}

std::vector<SpeakerLayout> findSpeakerLayouts(const LayoutPlaces& places)
{
    return findLayouts(places, [](const juce::File&) { return mainZone; });
}

std::vector<SpeakerLayout> findBoothLayouts(const LayoutPlaces& places)
{
    return findLayouts(places, boothZoneIn);
}

juce::String boothZoneIn(const juce::File& layout)
{
    return layout.getChildFile(boothZone + ".decoder.json").existsAsFile() ? boothZone : mainZone;
}

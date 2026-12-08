// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <juce_core/juce_core.h>

#include <vector>

// The loudspeaker layouts A3 Tunes can play to: a3-core's speaker variants, walked as the Core's
// ZONES page walks them (a3::zoneVariants: its user folder, its package's, then the user's saved
// ones), and Tunes' own under ~/.config/a3-tunes/layouts/<name>/, in the same format (IEM's
// AllRADecoder design as main.decoder.json + main.parameters.json, an optional variant.json
// naming it). Only the main zone is played. A machine without a3-core and without layouts of its
// own has none: then speakers are unavailable and the phones stay.
struct LayoutPlaces
{
    juce::File coreUser;      // ~/.config/a3/engine/spatial
    juce::File coreInstalled; // /usr/share/a3-engine/spatial, from the a3-core package
    juce::File tunes;         // ~/.config/a3-tunes/layouts
};

// The places for a home; nothing at all for an empty home (a test that does not care).
LayoutPlaces layoutPlacesIn(const juce::File& home);

struct SpeakerLayout
{
    juce::File directory;
    juce::String name;     // variant.json's, else the folder's
    bool fromCore = false; // false: Tunes' own
    int outputs = 0;       // the main zone's ports (sub, then tops); 0 when it cannot be read
    juce::String problem;  // why it cannot be read ("<file>: <reason>"); empty when it can
    juce::String zone = "main"; // the zone read: "main", or "booth" for the Booth of a variant that has one

    // "Default 4.1 (5 outputs, A3 Core)", or the problem.
    juce::String describe() const;
};

// Core's first, in the Core's order, then Tunes' own by folder name. Each is read once to count
// its outputs; one that cannot be read is listed with its problem.
std::vector<SpeakerLayout> findSpeakerLayouts(const LayoutPlaces&);
// The same layouts as the Booth decodes them (SpeakerDecoder::loadBooth): each read for its booth zone
// where it has one, else its main zone.
std::vector<SpeakerLayout> findBoothLayouts(const LayoutPlaces&);
// The zone of `layout` the Booth decodes: "booth" when it has a booth.decoder.json (a Core variant, as
// a3-core decodes its booth), else "main".
juce::String boothZoneIn(const juce::File& layout);

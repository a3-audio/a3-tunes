// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
// The speaker layouts the tests play to (tests/fixtures/speaker-layouts): a3-core's shipped
// Default 4.1 (sub on 1, four tops on 2-5) and its old REAPER booth 6.1 as a main zone (sub on 1,
// six tops on 2-6 and 9, channels 7 and 8 routed nowhere).
#pragma once

#include "ui/SpeakerLayouts.h"

#include <juce_core/juce_core.h>

namespace speakerfix
{
inline juce::File layoutFixture(const juce::String& name)
{
    return juce::File(A3TUNES_FIXTURES_DIR).getChildFile("speaker-layouts").getChildFile(name);
}

// Places under `root` that exist but hold nothing yet.
inline LayoutPlaces emptyPlaces(const juce::File& root)
{
    LayoutPlaces places{root.getChildFile("home/.config/a3/engine/spatial"),
                        root.getChildFile("usr/share/a3-engine/spatial"),
                        root.getChildFile("home/.config/a3-tunes/layouts")};
    places.coreUser.createDirectory();
    places.tunes.createDirectory();
    return places;
}

inline void copyLayout(const juce::String& fixture, const juce::File& to)
{
    to.createDirectory();
    layoutFixture(fixture).copyDirectoryTo(to);
}
} // namespace speakerfix

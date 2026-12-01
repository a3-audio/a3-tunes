// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
// The speaker layouts the tests play to (tests/fixtures/speaker-layouts): a3-core's shipped
// Default 4.1 (sub on 1, four tops on 2-5) and its old REAPER booth 6.1 as a main zone (sub on 1,
// six tops on 2-6 and 9, channels 7 and 8 routed nowhere).
#pragma once

#include "ui/SpeakerLayouts.h"
#include "ui/SpeakerOutput.h"

#include <AllRadDesign.h>

#include <juce_core/juce_core.h>

#include <map>
#include <vector>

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

// Tunes' own JACK client as SpeakerOutput sees it: a graph with eight playback ports, every open,
// close and link noted. `refusal` set: the client does not open (no JACK server, say).
struct FakePorts
{
    juce::StringArray playback{"system:playback_1", "system:playback_2", "system:playback_3", "system:playback_4",
                               "system:playback_5", "system:playback_6", "system:playback_7", "system:playback_8"};
    juce::String refusal;
    std::vector<juce::StringArray> opened; // the port names of every open, in order
    std::vector<juce::StringArray> links;  // the peers of every link, in order
    int closed = 0;
    bool isOpen = false;

    SpeakerPorts hooks()
    {
        return {[this](const juce::StringArray& names) {
                    if (refusal.isNotEmpty())
                    {
                        isOpen = false;
                        return refusal;
                    }
                    opened.push_back(names);
                    isOpen = true;
                    return juce::String();
                },
                [this] {
                    ++closed;
                    isOpen = false;
                },
                [this] { return isOpen ? playback : juce::StringArray(); },
                [this](const juce::StringArray& peers) { links.push_back(peers); }};
    }
};

inline juce::StringArray playbackPorts(int first, int count)
{
    juce::StringArray ports;
    for (int i = first; i < first + count; ++i)
        ports.add("system:playback_" + juce::String(i));
    return ports;
}
// A fixture's IEM table, as rows typed into the layout editor.
inline std::vector<a3::Loudspeaker> loudspeakersOf(const juce::String& fixture)
{
    const auto file = juce::JSON::parse(layoutFixture(fixture).getChildFile("main.decoder.json").loadFileAsString());
    const auto& rows = file["LoudspeakerLayout"]["Loudspeakers"];
    std::vector<a3::Loudspeaker> speakers;
    for (int i = 0; i < rows.size(); ++i)
        speakers.push_back({(float)rows[i]["Azimuth"], (float)rows[i]["Elevation"], (float)rows[i]["Radius"],
                            (bool)rows[i]["IsImaginary"], (int)rows[i]["Channel"], (float)rows[i]["Gain"]});
    return speakers;
}

// Every file under `directory` (relative path -> content): a folder that must never change is
// compared before and after.
inline std::map<juce::String, juce::String> filesIn(const juce::File& directory)
{
    std::map<juce::String, juce::String> files;
    for (const auto& file : directory.findChildFiles(juce::File::findFiles, true))
        files[file.getRelativePathFrom(directory)] = file.loadFileAsString();
    return files;
}

// The names directly in `directory`, hidden ones included (a staging folder left behind shows).
inline juce::StringArray entriesIn(const juce::File& directory)
{
    juce::StringArray names;
    for (const auto& child : directory.findChildFiles(juce::File::findFilesAndDirectories, false))
        names.add(child.getFileName());
    names.sort(false);
    return names;
}
} // namespace speakerfix

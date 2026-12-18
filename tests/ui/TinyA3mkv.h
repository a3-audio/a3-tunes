// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
// Small valid .a3mkv files for the GUI tests, written with a3t's own writer.
#pragma once

#include "TestAudio.h"

#include <a3t/Writer.h>

#include <gtest/gtest.h>

#include <cmath>
#include <functional>
#include <optional>

namespace tiny
{
constexpr int rate = 44100;

// What track `track` (0 the original, n stem n) holds at frame `i` of channel `channel`: a sine
// of its own pitch, so a test can tell the tracks apart and compare decoded samples.
inline float sample(int track, int channel, juce::int64 i)
{
    const auto hz = 220.0 + 110.0 * track + 3.0 * channel;
    return 0.25f * (float)std::sin(2.0 * testaudio::pi * hz * (double)i / rate);
}

struct Spec
{
    int stems = 4;
    double seconds = 2.0;
    bool waveform = true;
    bool flatWaveform = false; // the stored peaks all 0: a silent track's picture
    int columnsPerSecond = 50;
    bool grid = true; // at `bpm`, first beat at `firstBeat`
    double bpm = 120.0;
    double firstBeat = 0.5;
    bool gridCorrected = false;
    // Every track silent: nothing for a deck's background tempo analysis to find a grid in (a set without a
    // grid stays without one).
    bool silent = false;
    bool noOriginal = false; // built from stems alone (a3t build --no-original): track 0 is the writer's silence
    std::vector<a3t::Event> events;
    std::vector<a3t::Cue> cues;
    std::vector<a3t::Loop> loops;
    juce::String title = "Tiny";
    juce::String artist; // the track block's own field, empty as in a converted file
    std::vector<a3t::SourceTag> tags; // the original's tags, verbatim
    juce::StringArray myTags;         // the DJ's own (the TAGS page's)
    juce::String genre;
    juce::StringArray stemLabels{"Drums", "Bass", "Other", "Vocals"};
    std::optional<a3t::StemSource> stemSource;
};

// The waveform the fixture stores: track t's columns all span -(20 + 20 t) .. 20 + 20 t (capped
// at 127). Known values for the paint tests.
inline a3t::Waveform waveformFor(const Spec& spec)
{
    a3t::Waveform w;
    w.tracks = 1 + spec.stems;
    w.columnsPerSecond = spec.columnsPerSecond;
    const auto columns = (int)std::ceil(spec.seconds * spec.columnsPerSecond);
    for (int t = 0; t < w.tracks; ++t)
        for (int c = 0; c < columns; ++c)
        {
            const auto peak = spec.flatWaveform ? (std::int8_t)0 : (std::int8_t)std::min(127, 20 + 20 * t);
            w.peaks.push_back((std::int8_t)-peak);
            w.peaks.push_back(peak);
        }
    return w;
}

inline a3t::Event shot(int stem, double beat)
{
    a3t::Event e;
    e.type = a3t::EventType::shot;
    e.stem = stem;
    e.beat = beat;
    return e;
}

// Writes `<dir>/<name>.a3mkv`; fails the calling test (and returns an empty File) if it cannot.
inline juce::File write(const juce::File& dir, const juce::String& name, const Spec& spec = {})
{
    const auto sources = dir.getChildFile("sources-" + juce::Uuid().toString());
    sources.createDirectory();
    a3t::WriteRequest request;
    testaudio::Format format;
    for (int track = 0; track <= spec.stems; ++track)
    {
        const auto file = sources.getChildFile("track" + juce::String(track) + ".flac");
        const bool written = testaudio::write(file, spec.seconds, format,
                                              [track, silent = spec.silent](int c, juce::int64 i) {
                                                  return silent ? 0.0f : sample(track, c, i);
                                              });
        EXPECT_TRUE(written) << file.getFullPathName();
        if (track == 0)
        {
            if (spec.noOriginal)
                request.noOriginal = true;
            else
                request.original = file;
        }
        else
            request.stems.push_back(file);
    }

    request.data.uuid = a3t::newUuid();
    request.data.track.title = spec.title;
    request.data.track.artist = spec.artist;
    request.data.track.tags = spec.tags;
    request.data.track.myTags = spec.myTags;
    request.data.track.genre = spec.genre;
    if (spec.artist.isEmpty() && spec.tags.empty())
        request.data.track.artist = "Fixture"; // the default; a spec that sets artist or tags decides itself
    for (int s = 0; s < std::min(spec.stems, a3t::numStems); ++s)
        request.data.stems[(size_t)s].label = spec.stemLabels[s];
    request.data.stemSource = spec.stemSource;
    if (spec.grid)
    {
        a3t::Grid grid;
        grid.bpm = spec.bpm;
        grid.firstBeat = spec.firstBeat;
        grid.corrected = spec.gridCorrected;
        request.data.analysis.grid = grid;
    }
    request.data.events = spec.events;
    request.data.cues = spec.cues;
    request.data.loops = spec.loops;
    if (spec.waveform)
        request.attachments.waveform = waveformFor(spec);
    request.output = dir.getChildFile(name + ".a3mkv");

    const auto result = a3t::writeTrack(request);
    sources.deleteRecursively();
    EXPECT_TRUE(result.ok) << result.error;
    return result.ok ? request.output : juce::File();
}

struct TempDir
{
    juce::File dir = juce::File::getSpecialLocation(juce::File::tempDirectory)
                         .getChildFile("a3tunes-ui-" + juce::Uuid().toString());
    TempDir() { dir.createDirectory(); }
    ~TempDir() { dir.deleteRecursively(); }
};

// The maintainer's library, read only; tests that use it skip when it is absent.
inline juce::File realLibrary()
{
    return juce::File("/mnt/media/backfill-copy/stems");
}
} // namespace tiny

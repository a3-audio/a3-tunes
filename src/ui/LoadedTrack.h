// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <a3t/Attachments.h>
#include <a3t/Events.h>
#include <a3t/Reader.h>

#include <memory>
#include <optional>
#include <vector>

// The prepare limit: a longer track is refused before any buffer is sized from it.
constexpr double maxTrackSeconds = 20.0 * 60.0;
constexpr int editorSampleRate = 44100;

// What the editor knows about an open file, read once through the capped readers. Immutable
// once loaded, so the strip, the engine and a loader thread can share it.
struct LoadedTrack
{
    juce::File file;
    a3t::OpenResult open;                  // status damaged: the original still plays, data is empty
    std::optional<a3t::Waveform> waveform; // none: the strip says so
    std::vector<a3t::Event> events;        // sorted as a3t::EventList sorts

    int audioTracks() const { return open.layout.audioTracks; }
    int stemCount() const { return open.layout.stemCount(); }
};

struct LoadResult
{
    std::shared_ptr<const LoadedTrack> track; // null when refused
    juce::String error;                       // why it was refused; empty when loaded
};

// Why the editor will not open a file it opened this way; empty when it will. A damaged file is
// opened (the original plays). The length is the declared one, so nothing has been allocated.
juce::String refusalFor(const a3t::OpenResult&);

// Opens the file (with its sidecar), refuses it as refusalFor says, else reads its waveform.
LoadResult loadTrack(const juce::File&);

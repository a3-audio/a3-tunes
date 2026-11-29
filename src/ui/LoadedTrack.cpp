// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "LoadedTrack.h"

juce::String refusalFor(const a3t::OpenResult& open)
{
    switch (open.status)
    {
        case a3t::Status::none:
            return "not a readable .a3mkv file" + (open.error.isNotEmpty() ? ": " + open.error : juce::String());
        case a3t::Status::newer:
            return "made with a newer format version than this A3 Tunes reads";
        case a3t::Status::ok:
        case a3t::Status::damaged:
            break;
    }
    const auto& layout = open.layout;
    if (layout.audioTracks <= 0 || layout.lengthFrames <= 0)
        return "the file has no audio";
    if (layout.sampleRate != editorSampleRate)
        return "sample rate " + juce::String(layout.sampleRate) + " Hz; A3 Tunes plays only "
               + juce::String(editorSampleRate) + " Hz";
    if ((double)layout.lengthFrames / layout.sampleRate > maxTrackSeconds)
        return "the file says it is " + juce::String((double)layout.lengthFrames / layout.sampleRate / 60.0, 1)
               + " minutes long; tracks over " + juce::String(juce::roundToInt(maxTrackSeconds / 60.0))
               + " minutes are not opened";
    return {};
}

LoadResult loadTrack(const juce::File& file)
{
    auto track = std::make_shared<LoadedTrack>();
    track->file = file;
    track->open = a3t::openTrackWithSidecar(file);
    if (auto refusal = refusalFor(track->open); refusal.isNotEmpty())
        return {nullptr, refusal};

    track->waveform = a3t::readWaveform(file);
    track->events = track->open.data.events;
    a3t::sortEvents(track->events);
    return {std::move(track), {}};
}

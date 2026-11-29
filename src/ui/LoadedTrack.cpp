// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "LoadedTrack.h"

#include <algorithm>
#include <limits>

juce::int64 previewBytes(juce::int64 frames, int channels, int tracks)
{
    constexpr auto most = std::numeric_limits<juce::int64>::max();
    if (frames < 0 || channels < 0 || tracks < 0)
        return most;
    const auto bytes = (long double)frames * channels * (long double)sizeof(float) * tracks;
    return bytes >= (long double)most ? most : (juce::int64)bytes;
}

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
    const auto largestSet = std::max(1, layout.stemCount());
    if (previewBytes(layout.lengthFrames, previewMaxChannels, largestSet) > previewBudgetBytes)
        return "too long for the preview in this version: the file says it is "
               + juce::String((double)layout.lengthFrames / layout.sampleRate / 60.0, 1) + " minutes with "
               + juce::String(largestSet) + " tracks to hold; the preview holds at most "
               + juce::String((double)previewBudgetBytes / (1 << 30), 1) + " GiB";
    return {};
}

FileStamp stampOf(const juce::File& file)
{
    if (!file.existsAsFile())
        return {};
    return {file.getSize(), file.getLastModificationTime().toMilliseconds()};
}

LoadResult loadTrack(const juce::File& file)
{
    auto track = std::make_shared<LoadedTrack>();
    track->file = file;
    track->stamp = stampOf(file);
    track->open = a3t::openTrackWithSidecar(file);
    if (auto refusal = refusalFor(track->open); refusal.isNotEmpty())
        return {nullptr, refusal};

    track->waveform = a3t::readWaveform(file);
    track->events = track->open.data.events;
    a3t::sortEvents(track->events);
    return {std::move(track), {}};
}

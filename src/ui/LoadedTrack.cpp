// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "LoadedTrack.h"

#include "../InputTags.h"

#include "DroppedFile.h"

#include <a3t/Sidecar.h>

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

namespace
{
LoadResult loadClassified(const DroppedFile& dropped)
{
    if (dropped.kind == DroppedKind::refused)
        return {nullptr, dropped.refusal};
    if (dropped.kind != DroppedKind::plainAudio)
        return {nullptr, dropped.file.getFileName() + " is not a plain WAV, AIFF or FLAC file"};
    auto track = std::make_shared<LoadedTrack>();
    track->file = dropped.file;
    track->stamp = stampOf(dropped.file);
    track->source = TrackSource::originalOnly;
    track->open.status = a3t::Status::ok;
    track->open.layout.audioTracks = 1;
    track->open.layout.sampleRate = dropped.sampleRate;
    track->open.layout.lengthFrames = dropped.lengthFrames;
    track->separable = dropped.separable;
    track->notSeparable = dropped.notSeparable;
    return {std::move(track), {}};
}
} // namespace

LoadResult loadTrack(const juce::File& file)
{
    // Only a name that is not .a3mkv goes to the classifier: an .a3mkv keeps its own refusal texts.
    if (!file.hasFileExtension("a3mkv"))
        if (const auto dropped = classifyDropped(file); dropped.kind != DroppedKind::a3mkv)
            return loadClassified(dropped);

    auto track = std::make_shared<LoadedTrack>();
    track->file = file;
    track->stamp = stampOf(file);
    const auto beside = a3t::sidecarFileFor(file);
    auto besideBytes = setwrite::bytesOf(beside);
    track->open = a3t::openTrackWithSidecar(file);
    if (auto refusal = refusalFor(track->open); refusal.isNotEmpty())
        return {nullptr, refusal};
    track->sidecar = rigSidecarOf(track->open, beside, std::move(besideBytes));
    if (track->sidecar.state == RigSidecar::State::untouched && track->open.appliedSidecar != juce::File())
    {
        // The reader took it (a v1 file belongs by name): Tunes shows the file's own instead.
        track->open.data = a3t::openTrack(file).data;
        track->open.appliedSidecar = juce::File();
    }

    fillEmptyFromSourceTags(track->open.data.track);
    track->waveform = a3t::readWaveform(file);
    track->events = track->open.data.events;
    a3t::sortEvents(track->events);
    return {std::move(track), {}};
}


LoadResult loadPlainAudio(const juce::File& file)
{
    return loadClassified(classifyDropped(file));
}

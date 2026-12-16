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
constexpr int hashedHeadBytes = 1024 * 1024;

// FNV-1a over the first bytes: not a secret, only a change detector.
juce::uint64 hashOfHead(const juce::File& file)
{
    juce::FileInputStream stream(file);
    if (!stream.openedOk())
        return 0;
    juce::HeapBlock<juce::uint8> bytes(hashedHeadBytes);
    const auto count = stream.read(bytes, hashedHeadBytes);
    juce::uint64 hash = 14695981039346656037ull;
    for (int i = 0; i < count; ++i)
        hash = (hash ^ bytes[i]) * 1099511628211ull;
    return hash;
}
} // namespace

FileStamp stampOf(const juce::File& file)
{
    if (!file.existsAsFile())
        return {};
    return {file.getSize(), file.getLastModificationTime().toMilliseconds(), hashOfHead(file)};
}

namespace
{
juce::MemoryBlock bytesOf(const juce::File& file)
{
    juce::MemoryBlock bytes;
    if (file.existsAsFile())
        file.loadFileAsData(bytes);
    return bytes;
}

// Why Tunes leaves a sidecar alone, in StemDeck's words (TrackEvents::a3mkvNote); empty for one it
// shows and may fold.
juce::String whyUntouched(const a3t::LoadedSidecar& loaded, const a3t::A3tData& data)
{
    if (loaded.status == a3t::Status::damaged)
        return "damaged";
    if (loaded.status == a3t::Status::newer)
        return "from a newer version";
    if (!a3t::belongsTo(loaded.sidecar, data))
        return "of another track";
    // StemDeck's v1 events file knows shots only; overlaid whole it would hide the file's positions.
    if (loaded.sidecar.basedOnUuid.isEmpty())
        return "an old v1 events file (shots only)";
    return {};
}

// `besideBytes` were read before the reader opened the file, so a sidecar the rig rewrites while
// Tunes loads shows up as changed when it is folded.
RigSidecar rigSidecarOf(const a3t::OpenResult& opened, const juce::File& beside, juce::MemoryBlock besideBytes)
{
    if (opened.status != a3t::Status::ok)
        return {};
    RigSidecar sidecar;
    sidecar.file = opened.appliedSidecar != juce::File() ? opened.appliedSidecar : beside;
    if (!sidecar.file.existsAsFile())
        return {};
    sidecar.bytes = sidecar.file == beside ? std::move(besideBytes) : bytesOf(sidecar.file);
    const auto name = sidecar.file.getFileName();
    if (const auto why = whyUntouched(a3t::loadSidecar(sidecar.file), opened.data); why.isNotEmpty())
    {
        sidecar.state = RigSidecar::State::untouched;
        sidecar.note = "sidecar " + name + " " + why + ": the file's own events are shown; Tunes does not touch "
                       "it, edits are not saved";
        return sidecar;
    }
    sidecar.state = RigSidecar::State::applied;
    sidecar.note = "rig edits (sidecar) included: " + name + "; to save, Fold sidecar into file";
    return sidecar;
}
} // namespace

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
    auto besideBytes = bytesOf(beside);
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

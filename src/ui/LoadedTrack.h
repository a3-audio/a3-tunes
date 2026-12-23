// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "../SetWrite.h"
#include "HandoverLevels.h"

#include <a3t/Attachments.h>
#include <a3t/Events.h>
#include <a3t/Reader.h>

#include <memory>
#include <optional>
#include <vector>

constexpr int editorSampleRate = 44100;

// The memory the preview may hold for the tracks that play, as float samples: the one place this
// limit is set. Only the active mode's tracks (the stems, or the original) are held, so a file is
// opened when the larger of the two sets fits; a longer one is refused before any buffer is sized.
constexpr juce::int64 previewBudgetBytes = (juce::int64)3 << 29; // 1.5 GiB
constexpr int previewMaxChannels = 2;

// Bytes of float samples for `tracks` tracks of `frames` frames and `channels` channels; the
// largest int64 when that does not fit or `frames` is negative, so the result never wraps.
juce::int64 previewBytes(juce::int64 frames, int channels, int tracks);

// Where a track came from: an .a3mkv, or a plain WAV, AIFF or FLAC that has only its original (no
// stems, grid or events) and opens read-only.
enum class TrackSource
{
    a3mkv,
    originalOnly
};

// What the editor knows about an open file, read once through the capped readers. Immutable
// once loaded, so the strip, the engine and a loader thread can share it.
struct LoadedTrack
{
    juce::File file;
    FileStamp stamp;                       // taken before the file was read
    a3t::OpenResult open;                  // status damaged: the original still plays, data is empty
    std::optional<a3t::Waveform> waveform; // none: the strip says so
    std::vector<a3t::Event> events;        // sorted as a3t::EventList sorts; the effective ones
    RigSidecar sidecar;
    TrackSource source = TrackSource::a3mkv;
    bool separable = false;    // originalOnly: prepare would take the file
    juce::String notSeparable; // originalOnly and !separable: why not
    std::shared_ptr<const HandoverLevels> levels; // its stems' stored levels, for the Auto-DJ; none: not analysed

    bool originalOnly() const { return source == TrackSource::originalOnly; }
    // Without stems only the original can play, whatever mode was asked for.
    bool hasStems() const { return stemCount() > 0; }
    // An .a3mkv built from stems alone carries digital silence as track 0 and says so in a3t.json
    // (a3t::noOriginalSource): it has no original to play. A damaged file's data is empty, so its
    // track 0 counts as the original.
    bool hasOriginal() const { return originalOnly() || open.data.track.audio.source != a3t::noOriginalSource; }
    int audioTracks() const { return open.layout.audioTracks; }
    int stemCount() const { return open.layout.stemCount(); }
};

struct LoadResult
{
    std::shared_ptr<const LoadedTrack> track; // null when refused
    juce::String error;                       // why it was refused; empty when loaded
};

// Why the editor will not open a file it opened this way; empty when it will. A damaged file is
// opened (the original plays). The length is the declared one, counted at stereo against
// previewBudgetBytes, so nothing has been allocated.
juce::String refusalFor(const a3t::OpenResult&);

// Opens the file with the rig's sidecar over it (a3t::openTrackWithSidecar, as StemDeck's
// TrackEvents does), refuses it as refusalFor says, else reads its waveform. A sidecar that is not
// applied whole (StemDeck's v1 file of shots) leaves the file's own data shown.
// A plain WAV, AIFF or FLAC goes to loadPlainAudio; one the classifier refuses (DroppedFile) is
// refused with its reason.
LoadResult loadTrack(const juce::File&);

// A plain WAV, AIFF or FLAC as an original-only track: one audio track, its length the decoder's
// (DroppedFile::lengthFrames), no data, events or sidecar; the waveform is left to the session,
// which computes it in memory. Refused as classifyDropped refuses, and for anything else.
LoadResult loadPlainAudio(const juce::File&);

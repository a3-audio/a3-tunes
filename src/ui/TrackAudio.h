// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "LoadedTrack.h"

#include <atomic>
#include <memory>
#include <vector>

// One audio track of a file, decoded to float in memory: what the engine plays.
struct TrackAudio
{
    int sampleRate = editorSampleRate;
    juce::int64 frames = 0;
    std::vector<std::vector<float>> channels; // one or two, each `frames` long
};

// Whether a track of this many frames may be held in memory: 0 up to maxTrackSeconds at 44.1 kHz.
bool framesAllowed(juce::int64 frames);

// Decodes audio track `audioTrack` of the file through a3t's decoder. Memory is reserved from the
// declared length only when framesAllowed says so, and a decoder that runs past the cap is
// refused while decoding. Null with `error` set when the file, the track, its rate or its channel
// count will not do, when the decoder fails, or when `cancel` is set (checked between pieces).
std::shared_ptr<const TrackAudio> decodeTrackAudio(const juce::File&, int audioTrack, const std::atomic<bool>& cancel,
                                                   juce::String& error);

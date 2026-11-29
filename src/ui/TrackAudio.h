// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "LoadedTrack.h"

#include <atomic>
#include <functional>
#include <memory>
#include <vector>

// One audio track of a file, decoded to float in memory: what the engine plays.
struct TrackAudio
{
    int sampleRate = editorSampleRate;
    juce::int64 frames = 0;
    std::vector<std::vector<float>> channels; // one or two, each `frames` long
};

// Whether a track of this many frames and channels fits in `allowanceBytes` of float samples.
bool fitsAllowance(juce::int64 frames, int channels, juce::int64 allowanceBytes);

// Decodes audio track `audioTrack` of the file through a3t's decoder. Memory is reserved from the
// declared length only when it fits `allowanceBytes`, and a decoder that runs past it is refused
// while decoding. Null with `error` set when the file, the track, its rate or its channel count
// will not do, when it does not fit, when the decoder fails, or when `cancel` is set (checked
// between pieces).
std::shared_ptr<const TrackAudio> decodeTrackAudio(const juce::File&, int audioTrack, const std::atomic<bool>& cancel,
                                                   juce::String& error,
                                                   juce::int64 allowanceBytes = previewBudgetBytes);

// Decodes the tracks the active mode plays, all within one `budgetBytes`; `progress`, when set, is
// called before each track with (index in `audioTracks`, count). Empty with `error` set when any
// track fails, does not fit (the error then says "too long for the preview in this version"), or
// on `cancel`.
std::vector<std::shared_ptr<const TrackAudio>> decodeTrackSet(const juce::File&, const std::vector<int>& audioTracks,
                                                              const std::atomic<bool>& cancel, juce::String& error,
                                                              const std::function<void(int done, int total)>& progress = {},
                                                              juce::int64 budgetBytes = previewBudgetBytes);

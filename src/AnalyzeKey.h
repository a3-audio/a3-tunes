// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
// The ANALYZE chain's key step: the musical key of a set, found locally from its stereo original (no stems, no
// server) by a keydetect::KeyDetector (a3-analysis: libKeyFinder behind it) and written into a3t.json's analysis.key
// as Camelot ("8A") and musical ("Am"). Not a replacement, ever: a set that holds a key (the DJ typed it, or an
// earlier run found it) keeps it, in the file or in the rig's sidecar; to detect again, clear the KEY field.
//
// The detector gives a key or nothing (KeyDetector.h): silence, a track too short and a detector that finds none
// leave the set without a key, no note. What is stored has confidence 0: libKeyFinder measures none, and a key typed
// by hand is 1. A failure (the file does not read, the detector throws) is the note "key not detected: <reason>"
// and never fails the chain.
//
// The chain reads the original first (readMono, quick) and lets the detector work on that copy while the server
// analyses; only the write at the end touches the file, so no read ever meets the analysis's own write. prepare's one
// upload reads the input track itself (readInputMono) beside the server's job and writes the key into stage 1's set
// before its enrich step (Background).
#pragma once

#include "KeyDetector.h"

#include <juce_core/juce_core.h>

#include <functional>
#include <future>
#include <memory>
#include <optional>
#include <vector>

namespace analyzekey
{
// A longer track is read as its middle window: a key of the whole is a key of any four minutes of it, and the
// detector holds eight bytes a sample.
constexpr double maxSeconds = 240.0;

// Off unless a caller turns it on, as the enrich step: a test of the chain that is not about this step reads no audio.
struct Place
{
    bool enabled = false;
    std::shared_ptr<keydetect::KeyDetector> detector;

    bool active() const { return enabled && detector != nullptr; }
};

// The step on, with libKeyFinder; off when this build has none (the production callers use this).
Place libKeyFinderPlace();

// The original of a set as one channel (the mean of its channels), at its own rate.
struct Mono
{
    std::vector<float> samples;
    double rate = 0.0;
    juce::String failure; // why it was not read; empty when it was
};

// At most maxSeconds, from the middle; nothing is read once `cancelled` says so (failure "interrupted").
Mono readMono(const juce::File& a3mkv, const std::function<bool()>& cancelled);

// The same from prepare's input track (WAV, AIFF, FLAC: InputAudio.h), before any set is written.
Mono readInputMono(const juce::File& audio, const std::function<bool()>& cancelled);

struct Detection
{
    std::optional<keydetect::Key> key;
    juce::String failure; // the detector threw, or the audio was not read
};

// Never throws. Safe to run on another thread while the file is written: it holds its own copy of the audio.
Detection detect(keydetect::KeyDetector&, const Mono&);

struct Keyed
{
    bool ran = false;    // the step looked (the set had no key)
    bool set = false;    // a key was written
    juce::String camelot, musical;
    juce::String failure; // ran, not set: why, when it is a fault

    // "key not detected: <why>"; empty unless the step failed.
    juce::String note() const;
    // "key: 8A (Am)", "key: none found", or note(); empty when the step did not look.
    juce::String line() const;
};

// True when the file, or the rig's sidecar over it, holds a key (an unreadable file counts as none).
bool hasKey(const juce::File& a3mkv);

// Writes the detection as the set's key unless the set holds one by now; revision + 1 as the other steps do.
Keyed store(const juce::File& a3mkv, const Detection&);

// The step beside other work: `read` and the detector run on their own thread; finish() waits for them and writes the
// key into the set (store). Off (nothing runs, finish() is a no-op) when the place is not active.
class Background
{
public:
    Background() = default;
    Background(const Place&, std::function<Mono()> read);

    bool running() const { return pending.valid(); }
    Keyed finish(const juce::File& a3mkv);

private:
    std::future<Detection> pending;
};

// The whole step on one set, in order: skip when a key is there, read, detect, write.
Keyed keySet(const juce::File& a3mkv, const Place&, const std::function<bool()>& cancelled);
} // namespace analyzekey

// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
// What a file handed to the window is, from its first bytes and its audio header, before anything
// is decoded: an .a3mkv (the editor's own loader decides), a plain WAV, AIFF or FLAC that opens as
// an original-only track, or a refusal with a one-line reason. Reads only; never writes the file.
#pragma once

#include <juce_core/juce_core.h>

#include <vector>

// The container the first bytes say, whatever the name says.
enum class AudioType
{
    unknown,
    a3mkv, // Matroska (EBML)
    wav,   // RIFF/WAVE or RF64/WAVE
    aiff,  // FORM/AIFF or FORM/AIFC
    flac   // fLaC
};

AudioType audioTypeOfHeader(const void* bytes, size_t size);
AudioType audioTypeOf(const juce::File&);

enum class DroppedKind
{
    a3mkv,
    plainAudio,
    refused
};

// JUCE reads the header (prepare's gate reads the same) and a3t's decoder counts what will play:
// two decoders. A lossless file they disagree on by more than this has a header that lies (cut
// short, or a FLAC STREAMINFO written before the end); it still plays what the decoder finds,
// but is not handed to the paid separation, whose stems would not match it.
constexpr juce::int64 plainLengthToleranceFrames = 1;

// The facts the verdict is drawn from, so the rules are tested without files.
struct AudioFacts
{
    int sampleRate = 0, channels = 0;
    juce::int64 headerFrames = 0;  // JUCE's reader: what prepare would see
    juce::int64 decodedFrames = 0; // a3t's count: what plays
};

struct DroppedFile
{
    juce::File file;
    DroppedKind kind = DroppedKind::refused;
    AudioType type = AudioType::unknown;
    int sampleRate = 0, channels = 0;
    juce::int64 lengthFrames = 0; // what plays (a3t's count); the strip and the transport use it
    juce::int64 headerFrames = 0; // what the header says
    juce::String refusal;         // refused: why, one line, for the status line
    bool separable = false;       // plainAudio: prepare would take it
    juce::String notSeparable;    // plainAudio and !separable: why not
};

// The rules for a readable WAV, AIFF or FLAC, in order: no audio, not 44.1 kHz, more than two
// channels and too long for the preview are refused; longer than prepare's 20 minutes, or a header
// that disagrees with the decoder, plays but is not separable. `name` is the file name for the texts.
void judgePlainAudio(DroppedFile&, const AudioFacts&, const juce::String& name);

DroppedFile classifyDropped(const juce::File&);
// One result each, in the given order; folders come back refused.
std::vector<DroppedFile> classifyDropped(const juce::StringArray& paths);

// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <juce_audio_formats/juce_audio_formats.h>

#include <memory>
#include <optional>

// The formats prepare takes as input, everywhere it reads one (cost, waveform): WAV, AIFF and
// FLAC. Rate, depth and channels are free; the writer converts track 0 to 44.1 kHz / 24 bit.
// Anything else is refused with its extension named, never guessed at. nullptr on failure,
// with `problem` naming the file.
// Their extensions, ';'-separated (juce::File::hasFileExtension's form): a chooser's pattern is made from it.
extern const char* const inputAudioExtensions;

std::unique_ptr<juce::AudioFormatReader> openInputAudio(const juce::File& file, juce::String& problem);

// The input's length from its header; nullopt (with `problem` naming the file) for a file
// openInputAudio refuses or one that holds no audio.
std::optional<double> audioLengthSeconds(const juce::File& file, juce::String& problem);

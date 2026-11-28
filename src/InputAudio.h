// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <juce_audio_formats/juce_audio_formats.h>

#include <memory>

// The formats prepare takes as input, everywhere it reads one (cost, waveform): WAV, AIFF and
// FLAC. Rate, depth and channels are free; the writer converts track 0 to 44.1 kHz / 24 bit.
// Anything else is refused with its extension named, never guessed at. nullptr on failure,
// with `problem` naming the file.
std::unique_ptr<juce::AudioFormatReader> openInputAudio(const juce::File& file, juce::String& problem);

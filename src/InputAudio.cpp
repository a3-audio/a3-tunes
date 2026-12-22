// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "InputAudio.h"

const char* const inputAudioExtensions = "wav;wave;aif;aiff;aifc;flac";

namespace
{
bool hasInputExtension(const juce::File& file)
{
    return file.hasFileExtension(inputAudioExtensions);
}
} // namespace

std::unique_ptr<juce::AudioFormatReader> openInputAudio(const juce::File& file, juce::String& problem)
{
    if (!hasInputExtension(file))
    {
        const auto extension = file.getFileExtension().isNotEmpty() ? file.getFileExtension() : juce::String("(none)");
        problem = file.getFullPathName() + ": format " + extension + " is not supported; give WAV, AIFF or FLAC";
        return nullptr;
    }

    // Only these three, not registerBasicFormats: that one would also take Ogg or MP3 where
    // JUCE was built with them, which the writer's conversion is not checked against.
    juce::AudioFormatManager formats;
    formats.registerFormat(new juce::WavAudioFormat(), true);
    formats.registerFormat(new juce::AiffAudioFormat(), false);
    formats.registerFormat(new juce::FlacAudioFormat(), false);
    std::unique_ptr<juce::AudioFormatReader> reader(formats.createReaderFor(file));
    if (reader == nullptr || reader->sampleRate <= 0)
    {
        problem = "cannot read " + file.getFullPathName() + " as WAV, AIFF or FLAC";
        return nullptr;
    }
    return reader;
}

std::optional<double> audioLengthSeconds(const juce::File& file, juce::String& problem)
{
    // The readers take the length from the header (WAV/AIFF chunk sizes, FLAC STREAMINFO), so
    // nothing is decoded. Only a FLAC whose header says "length unknown" (encoded from a pipe)
    // makes JUCE's reader scan the file once.
    auto reader = openInputAudio(file, problem);
    if (reader == nullptr)
        return std::nullopt;
    if (reader->lengthInSamples <= 0)
    {
        problem = file.getFullPathName() + " holds no audio";
        return std::nullopt;
    }
    return (double)reader->lengthInSamples / reader->sampleRate;
}

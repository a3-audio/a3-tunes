// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
// Synthetic audio files for the tests: written through JUCE's own WAV and FLAC writers.
#pragma once

#include <juce_audio_formats/juce_audio_formats.h>

#include <cmath>
#include <cstring>
#include <map>
#include <string>
#include <functional>

namespace testaudio
{
// Runs a tool to its end; false when it is absent, fails or times out. Callers skip, not fail.
inline bool runTool(const juce::StringArray& command)
{
    juce::ChildProcess process;
    if (!process.start(command))
        return false;
    process.readAllProcessOutput();
    return process.waitForProcessToFinish(30000) && process.getExitCode() == 0;
}

// Copies `from` to `to` (same container as the extension of `to`) with the given tags, through
// the ffmpeg binary. JUCE's own writers cannot write Vorbis comments. `streamTags` go to the first
// audio stream instead of the container.
inline bool tagWithFfmpeg(const juce::File& from, const juce::File& to,
                          const std::map<std::string, std::string>& tags,
                          const std::map<std::string, std::string>& streamTags = {})
{
    juce::StringArray command{"ffmpeg", "-v", "error", "-y", "-i", from.getFullPathName(), "-map_metadata", "-1"};
    for (const auto& [key, value] : tags)
    {
        command.add("-metadata");
        command.add(juce::String(key) + "=" + juce::String::fromUTF8(value.c_str()));
    }
    for (const auto& [key, value] : streamTags)
    {
        command.add("-metadata:s:a:0");
        command.add(juce::String(key) + "=" + juce::String::fromUTF8(value.c_str()));
    }
    command.add(to.getFullPathName());
    return runTool(command) && to.existsAsFile();
}

constexpr double pi = 3.14159265358979323846;

struct Format
{
    double sampleRate = 44100.0;
    int channels = 2;
    int bits = 24;
    bool flac = true; // else WAV
    bool aiff = false; // AIFF, whatever `flac` says
};

// Writes `seconds` of sample(channel, index) to `file`; false if JUCE cannot write it.
inline bool write(const juce::File& file, double seconds, const Format& format,
                  const std::function<float(int, juce::int64)>& sample)
{
    file.deleteFile();
    std::unique_ptr<juce::OutputStream> stream(file.createOutputStream().release());
    if (stream == nullptr)
        return false;
    auto options = juce::AudioFormatWriterOptions{}
                       .withSampleRate(format.sampleRate)
                       .withNumChannels(format.channels)
                       .withBitsPerSample(format.bits);
    juce::FlacAudioFormat flac;
    juce::WavAudioFormat wav;
    juce::AiffAudioFormat aiff;
    auto writer = format.aiff   ? aiff.createWriterFor(stream, options)
                  : format.flac ? flac.createWriterFor(stream, options)
                                : wav.createWriterFor(stream, options);
    if (writer == nullptr)
        return false;

    const auto total = (juce::int64)std::llround(seconds * format.sampleRate);
    juce::AudioBuffer<float> block(format.channels, 4096);
    for (juce::int64 done = 0; done < total; done += block.getNumSamples())
    {
        const auto count = (int)std::min<juce::int64>(block.getNumSamples(), total - done);
        for (int c = 0; c < format.channels; ++c)
            for (int i = 0; i < count; ++i)
                block.setSample(c, i, sample(c, done + i));
        if (!writer->writeFromAudioSampleBuffer(block, 0, count))
            return false;
    }
    return true;
}

inline bool writeSine(const juce::File& file, double seconds, float amplitude, const Format& format = {})
{
    return write(file, seconds, format, [&](int, juce::int64 i) {
        return amplitude * (float)std::sin(2.0 * pi * 441.0 * (double)i / format.sampleRate);
    });
}

// A decaying hit of a sine at `hz` starting `t` seconds after its onset, 0 before and after it.
inline float hit(double t, double hz, float level, double decay, double length)
{
    if (t < 0.0 || t >= length)
        return 0.0f;
    return level * (float)std::exp(-t / decay) * (float)std::sin(2.0 * pi * hz * t);
}

// Stem `slot` (0..3) of a 120 BPM track whose first beat is at 0.25 s: a kick on every beat and
// a high tick on every off-beat (slot 0), a bass note a beat (1), a quiet pad (2), a lead (3).
inline float groove(int slot, double t)
{
    constexpr double beat = 0.5, firstBeat = 0.25;
    const auto sinceBeat = std::fmod(t - firstBeat + 100.0 * beat, beat);
    switch (slot)
    {
        case 0:
            return hit(sinceBeat, 60.0, 0.8f, 0.08, 0.15) + hit(sinceBeat - beat / 2, 6000.0, 0.3f, 0.01, 0.03);
        case 1:
            return hit(sinceBeat, 55.0, 0.4f, 0.2, 0.45);
        case 2:
            return 0.05f * (float)std::sin(2.0 * pi * 220.0 * t);
        default:
            return hit(std::fmod(t, 2.0), 660.0, 0.2f, 0.5, 1.5);
    }
}

inline bool writeGrooveStem(const juce::File& file, int slot, double seconds, const Format& format = {})
{
    return write(file, seconds, format, [&](int, juce::int64 i) { return groove(slot, (double)i / format.sampleRate); });
}

// The four stems summed: what an original of the groove would be.
inline bool writeGrooveMix(const juce::File& file, double seconds, const Format& format)
{
    return write(file, seconds, format, [&](int, juce::int64 i) {
        const auto t = (double)i / format.sampleRate;
        return 0.5f * (groove(0, t) + groove(1, t) + groove(2, t) + groove(3, t));
    });
}
} // namespace testaudio

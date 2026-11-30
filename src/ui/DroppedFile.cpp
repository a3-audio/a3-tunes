// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "DroppedFile.h"

#include "LoadedTrack.h"

#include <Prepare.h>
#include <a3t/Audio.h>

#include <juce_audio_formats/juce_audio_formats.h>

#include <cstring>

namespace
{
constexpr size_t headerBytes = 12;

bool startsWith(const juce::uint8* bytes, size_t size, size_t offset, const char* tag)
{
    const auto length = std::strlen(tag);
    return size >= offset + length && std::memcmp(bytes + offset, tag, length) == 0;
}

juce::String typeName(AudioType type)
{
    switch (type)
    {
        case AudioType::wav: return "WAV";
        case AudioType::aiff: return "AIFF";
        case AudioType::flac: return "FLAC";
        case AudioType::a3mkv: return "Matroska";
        case AudioType::unknown: break;
    }
    return "unknown";
}

// The type a name promises; unknown for a name prepare would not take.
AudioType typeOfName(const juce::File& file)
{
    if (file.hasFileExtension("wav;wave"))
        return AudioType::wav;
    if (file.hasFileExtension("aif;aiff;aifc"))
        return AudioType::aiff;
    if (file.hasFileExtension("flac"))
        return AudioType::flac;
    if (file.hasFileExtension("a3mkv"))
        return AudioType::a3mkv;
    return AudioType::unknown;
}

// The reader of exactly the header's format, never chosen by the name.
std::unique_ptr<juce::AudioFormatReader> readerFor(const juce::File& file, AudioType type)
{
    std::unique_ptr<juce::AudioFormat> format;
    if (type == AudioType::wav)
        format = std::make_unique<juce::WavAudioFormat>();
    else if (type == AudioType::aiff)
        format = std::make_unique<juce::AiffAudioFormat>();
    else if (type == AudioType::flac)
        format = std::make_unique<juce::FlacAudioFormat>();
    auto stream = file.createInputStream();
    if (format == nullptr || stream == nullptr)
        return nullptr;
    std::unique_ptr<juce::AudioFormatReader> reader(format->createReaderFor(stream.release(), true));
    if (reader == nullptr || reader->sampleRate <= 0)
        return nullptr;
    return reader;
}

// The editor's own budget rule (refusalFor), for one track of this length.
a3t::OpenResult plainLayout(const AudioFacts& facts)
{
    a3t::OpenResult open;
    open.status = a3t::Status::ok;
    open.layout.audioTracks = 1;
    open.layout.sampleRate = facts.sampleRate;
    open.layout.lengthFrames = facts.decodedFrames;
    return open;
}

DroppedFile refused(DroppedFile dropped, const juce::String& why)
{
    dropped.kind = DroppedKind::refused;
    dropped.refusal = why;
    dropped.separable = false;
    return dropped;
}
} // namespace

AudioType audioTypeOfHeader(const void* data, size_t size)
{
    const auto* bytes = static_cast<const juce::uint8*>(data);
    if (startsWith(bytes, size, 0, "\x1a\x45\xdf\xa3"))
        return AudioType::a3mkv;
    if (startsWith(bytes, size, 0, "fLaC"))
        return AudioType::flac;
    if ((startsWith(bytes, size, 0, "RIFF") || startsWith(bytes, size, 0, "RF64")) && startsWith(bytes, size, 8, "WAVE"))
        return AudioType::wav;
    if (startsWith(bytes, size, 0, "FORM") && (startsWith(bytes, size, 8, "AIFF") || startsWith(bytes, size, 8, "AIFC")))
        return AudioType::aiff;
    return AudioType::unknown;
}

AudioType audioTypeOf(const juce::File& file)
{
    juce::FileInputStream in(file);
    if (!in.openedOk())
        return AudioType::unknown;
    juce::uint8 bytes[headerBytes] = {};
    const auto read = in.read(bytes, (int)headerBytes);
    return audioTypeOfHeader(bytes, read > 0 ? (size_t)read : 0);
}

void judgePlainAudio(DroppedFile& dropped, const AudioFacts& facts, const juce::String& name)
{
    dropped.kind = DroppedKind::plainAudio;
    dropped.sampleRate = facts.sampleRate;
    dropped.channels = facts.channels;
    dropped.lengthFrames = facts.decodedFrames;
    dropped.headerFrames = facts.headerFrames;
    dropped.refusal.clear();
    dropped.separable = true;
    dropped.notSeparable.clear();

    if (facts.decodedFrames <= 0)
        dropped = refused(dropped, name + " holds no audio");
    else if (facts.sampleRate != editorSampleRate)
        dropped = refused(dropped, name + " is " + juce::String(facts.sampleRate)
                                       + " Hz; A3 Tunes plays and separates 44.1 kHz only: convert it first");
    else if (facts.channels < 1 || facts.channels > previewMaxChannels)
        dropped = refused(dropped, name + " has " + juce::String(facts.channels) + " channels; give mono or stereo");
    else if (const auto why = refusalFor(plainLayout(facts)); why.isNotEmpty())
        dropped = refused(dropped, name + ": " + why);
    else if (std::abs(facts.headerFrames - facts.decodedFrames) > plainLengthToleranceFrames)
    {
        dropped.separable = false;
        dropped.notSeparable = "its header says " + juce::String(facts.headerFrames) + " frames but it holds "
                               + juce::String(facts.decodedFrames) + ": it plays, but is not separated (cut short?)";
    }
    else if ((double)facts.decodedFrames / facts.sampleRate > longestTrackSeconds)
    {
        dropped.separable = false;
        dropped.notSeparable = "longer than 20 min: it plays here, but the separator takes 20 min at most";
    }
}

DroppedFile classifyDropped(const juce::File& file)
{
    DroppedFile dropped;
    dropped.file = file;
    const auto name = file.getFileName();
    if (file.isDirectory())
        return refused(dropped, name + " is a folder: add it as a library folder in Settings");
    if (!file.existsAsFile())
        return refused(dropped, name + " does not exist");

    const auto named = typeOfName(file);
    dropped.type = audioTypeOf(file);
    if (named == AudioType::a3mkv || dropped.type == AudioType::a3mkv)
    {
        dropped.kind = DroppedKind::a3mkv;
        return dropped;
    }
    if (named == AudioType::unknown)
    {
        const auto extension = file.getFileExtension().isNotEmpty() ? file.getFileExtension() : juce::String("(none)");
        return refused(dropped, name + ": " + extension + " files are not opened; open WAV, AIFF, FLAC or .a3mkv");
    }
    if (dropped.type == AudioType::unknown)
        return refused(dropped, "cannot read " + name + " as WAV, AIFF or FLAC");
    if (dropped.type != named)
        return refused(dropped, name + " holds " + typeName(dropped.type) + ", not what its name says: rename it");

    const auto reader = readerFor(file, dropped.type);
    if (reader == nullptr)
        return refused(dropped, "cannot read " + name + " as " + typeName(dropped.type));
    AudioFacts facts;
    facts.sampleRate = juce::roundToInt(reader->sampleRate);
    facts.channels = (int)reader->numChannels;
    facts.headerFrames = reader->lengthInSamples;
    // The decoder's own count, read without decoding (frame headers, packet sizes); it stops a frame
    // past what the preview could hold, so a header that understates costs no long count.
    const auto budgetFrames = previewBudgetBytes / (juce::int64)(sizeof(float) * (size_t)juce::jmax(1, facts.channels));
    const auto counted = a3t::countFramesQuickly(file, 0, budgetFrames + 1);
    if (!counted)
        return refused(dropped, "cannot count the audio of " + name + ": damaged, or too long for the preview");
    facts.decodedFrames = *counted;
    judgePlainAudio(dropped, facts, name);
    return dropped;
}

std::vector<DroppedFile> classifyDropped(const juce::StringArray& paths)
{
    std::vector<DroppedFile> results;
    for (const auto& path : paths)
        results.push_back(classifyDropped(juce::File(path)));
    return results;
}

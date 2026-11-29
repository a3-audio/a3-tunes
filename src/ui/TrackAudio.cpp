// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "TrackAudio.h"

#include <a3t/Audio.h>

namespace
{
constexpr int pieceFrames = 1 << 16;
constexpr int maxChannels = 2;

juce::int64 maxFrames()
{
    return (juce::int64)(maxTrackSeconds * editorSampleRate);
}
} // namespace

bool framesAllowed(juce::int64 frames)
{
    return frames >= 0 && frames <= maxFrames();
}

std::shared_ptr<const TrackAudio> decodeTrackAudio(const juce::File& file, int audioTrack,
                                                   const std::atomic<bool>& cancel, juce::String& error)
{
    const auto decoder = a3t::TrackDecoder::open(file, audioTrack);
    if (decoder == nullptr)
    {
        error = "cannot decode track " + juce::String(audioTrack) + " of " + file.getFileName();
        return nullptr;
    }
    if (decoder->sampleRate() != editorSampleRate)
    {
        error = "track " + juce::String(audioTrack) + " is at " + juce::String(decoder->sampleRate()) + " Hz";
        return nullptr;
    }
    const auto channelCount = decoder->channels();
    if (channelCount < 1 || channelCount > maxChannels)
    {
        error = "track " + juce::String(audioTrack) + " has " + juce::String(channelCount) + " channels";
        return nullptr;
    }
    const auto declared = decoder->lengthFrames();
    if (!framesAllowed(declared))
    {
        error = "track " + juce::String(audioTrack) + " is longer than the limit";
        return nullptr;
    }

    auto audio = std::make_shared<TrackAudio>();
    audio->channels.resize((size_t)channelCount);
    std::vector<std::vector<float>> piece((size_t)channelCount, std::vector<float>(pieceFrames));
    std::vector<float*> planes;
    for (size_t c = 0; c < audio->channels.size(); ++c)
    {
        audio->channels[c].reserve((size_t)declared);
        planes.push_back(piece[c].data());
    }

    for (;;)
    {
        if (cancel.load())
        {
            error = "cancelled";
            return nullptr;
        }
        const auto read = decoder->read(planes.data(), pieceFrames);
        if (read <= 0)
            break;
        if (!framesAllowed(audio->frames + read))
        {
            error = "track " + juce::String(audioTrack) + " decodes longer than the limit";
            return nullptr;
        }
        for (size_t c = 0; c < audio->channels.size(); ++c)
            audio->channels[c].insert(audio->channels[c].end(), piece[c].begin(), piece[c].begin() + read);
        audio->frames += read;
    }
    if (decoder->failed())
    {
        error = "track " + juce::String(audioTrack) + " of " + file.getFileName() + " failed to decode";
        return nullptr;
    }
    return audio;
}

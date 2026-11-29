// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "TrackAudio.h"

#include <a3t/Audio.h>

namespace
{
constexpr int pieceFrames = 1 << 16;
const juce::String tooLong = "too long for the preview in this version";
} // namespace

bool fitsAllowance(juce::int64 frames, int channels, juce::int64 allowanceBytes)
{
    return frames >= 0 && previewBytes(frames, channels, 1) <= allowanceBytes;
}

std::shared_ptr<const TrackAudio> decodeTrackAudio(const juce::File& file, int audioTrack,
                                                   const std::atomic<bool>& cancel, juce::String& error,
                                                   juce::int64 allowanceBytes)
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
    if (channelCount < 1 || channelCount > previewMaxChannels)
    {
        error = "track " + juce::String(audioTrack) + " has " + juce::String(channelCount) + " channels";
        return nullptr;
    }
    const auto declared = decoder->lengthFrames();
    if (!fitsAllowance(declared, channelCount, allowanceBytes))
    {
        error = "track " + juce::String(audioTrack) + " is " + tooLong;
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
        if (!fitsAllowance(audio->frames + read, channelCount, allowanceBytes))
        {
            error = "track " + juce::String(audioTrack) + " decodes " + tooLong;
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

std::vector<std::shared_ptr<const TrackAudio>> decodeTrackSet(const juce::File& file, const std::vector<int>& audioTracks,
                                                              const std::atomic<bool>& cancel, juce::String& error,
                                                              const std::function<void(int done, int total)>& progress,
                                                              juce::int64 budgetBytes)
{
    std::vector<std::shared_ptr<const TrackAudio>> set;
    juce::int64 used = 0;
    for (size_t i = 0; i < audioTracks.size(); ++i)
    {
        if (progress)
            progress((int)i, (int)audioTracks.size());
        auto audio = decodeTrackAudio(file, audioTracks[i], cancel, error, budgetBytes - used);
        if (audio == nullptr)
            return {};
        used += previewBytes(audio->frames, (int)audio->channels.size(), 1);
        set.push_back(std::move(audio));
    }
    return set;
}

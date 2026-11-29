// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "PlaybackEngine.h"

#include <algorithm>

PlaybackEngine::PlaybackEngine()
{
    for (auto& gain : gains)
        gain.store(1.0f);
    std::atomic_store(&current, std::make_shared<const SourceSet>());
}

PlaybackEngine::~PlaybackEngine() = default;

void PlaybackEngine::setSources(std::vector<std::shared_ptr<const TrackAudio>> tracks)
{
    auto set = std::make_shared<SourceSet>();
    for (auto& track : tracks)
        if (track != nullptr && (int)set->tracks.size() < maxSources)
        {
            set->frames = std::max(set->frames, track->frames);
            set->tracks.push_back(std::move(track));
        }

    releaseRetired();
    retired.push_back(std::atomic_load(&current));
    std::atomic_store(&current, std::shared_ptr<const SourceSet>(std::move(set)));
}

void PlaybackEngine::releaseRetired()
{
    retired.erase(std::remove_if(retired.begin(), retired.end(), [](const auto& old) { return old.use_count() == 1; }),
                  retired.end());
}

int PlaybackEngine::sourceCount() const
{
    return (int)std::atomic_load(&current)->tracks.size();
}

void PlaybackEngine::setGain(int source, float gain)
{
    if (source >= 0 && source < maxSources)
        gains[(size_t)source].store(gain);
}

void PlaybackEngine::play()
{
    isPlaying.store(true);
}

void PlaybackEngine::pause()
{
    isPlaying.store(false);
}

juce::int64 PlaybackEngine::lengthFrames() const
{
    return std::atomic_load(&current)->frames;
}

void PlaybackEngine::seekFrames(juce::int64 frame)
{
    position.store(juce::jlimit((juce::int64)0, lengthFrames(), frame));
}

void PlaybackEngine::prepareToPlay(int, double) {}

void PlaybackEngine::releaseResources() {}

void PlaybackEngine::getNextAudioBlock(const juce::AudioSourceChannelInfo& info)
{
    info.clearActiveBufferRegion();
    if (!isPlaying.load())
        return;

    const auto set = std::atomic_load(&current);
    const auto start = position.load();
    const auto available = (int)juce::jlimit((juce::int64)0, (juce::int64)info.numSamples, set->frames - start);
    const auto outputs = std::min(2, info.buffer->getNumChannels());

    for (size_t s = 0; s < set->tracks.size(); ++s)
    {
        const auto& track = *set->tracks[s];
        const auto gain = gains[s].load();
        const auto count = (int)juce::jlimit((juce::int64)0, (juce::int64)available, track.frames - start);
        if (count == 0 || gain == 0.0f)
            continue;
        for (int out = 0; out < outputs; ++out)
        {
            const auto& channel = track.channels[(size_t)std::min(out, (int)track.channels.size() - 1)];
            info.buffer->addFrom(out, info.startSample, channel.data() + start, count, gain);
        }
    }

    position.store(start + available);
    if (available < info.numSamples)
        isPlaying.store(false);
}

// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "PlaybackEngine.h"

#include "SpatialPreview.h"

#include <algorithm>

PlaybackEngine::PlaybackEngine()
{
    for (auto& gain : gains)
        gain.store(1.0f);
    std::atomic_store(&current, std::make_shared<const SourceSet>());
}

PlaybackEngine::~PlaybackEngine() = default;

void PlaybackEngine::setSources(std::vector<std::shared_ptr<const TrackAudio>> tracks, SourceKind kind)
{
    auto set = std::make_shared<SourceSet>();
    set->kind = kind;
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

// The count moves before the position: a block that reads the new position reads the new count too
// (getNextAudioBlock reads them the other way round), so a jump is never taken for playing over.
void PlaybackEngine::seekFrames(juce::int64 frame)
{
    seeks.fetch_add(1);
    position.store(juce::jlimit((juce::int64)0, lengthFrames(), frame));
}

void PlaybackEngine::attachPreview(SpatialPreview* preview)
{
    spatial = preview;
}

bool PlaybackEngine::spatialSet(const SourceSet& set)
{
    return set.kind == SourceKind::stems && !set.tracks.empty() && (int)set.tracks.size() <= SpatialPreview::stems;
}

bool PlaybackEngine::previewApplies() const
{
    return spatial != nullptr && spatialSet(*std::atomic_load(&current));
}

bool PlaybackEngine::previewHeard() const
{
    return previewApplies() && previewOn() && spatial->prepared();
}

void PlaybackEngine::prepareToPlay(int samplesPerBlockExpected, double sampleRate)
{
    if (spatial != nullptr)
        spatial->prepare(sampleRate, samplesPerBlockExpected);
}

void PlaybackEngine::releaseResources() {}

void PlaybackEngine::getNextAudioBlock(const juce::AudioSourceChannelInfo& info)
{
    info.clearActiveBufferRegion();
    const auto start = position.load();
    const auto seekCount = seeks.load(); // after the position: see seekFrames
    if (!isPlaying.load())
    {
        if (spatial != nullptr)
            spatial->stand({start, seekCount}, info.numSamples);
        return;
    }

    const auto set = std::atomic_load(&current);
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

    if (spatial != nullptr && outputs == 2 && available > 0)
        renderPreview(*set, start, seekCount, available, info);

    position.store(start + available);
    if (available < info.numSamples)
        isPlaying.store(false);
}

// The stems from `start` handed to the preview, which turns the plain sum just written into its
// binaural render (or leaves it, when off and faded out).
void PlaybackEngine::renderPreview(const SourceSet& set, juce::int64 start, std::uint32_t seekCount, int count,
                                   const juce::AudioSourceChannelInfo& info)
{
    SpatialPreview::Stems stems{};
    const bool heard = spatialSet(set);
    if (heard)
        for (size_t s = 0; s < set.tracks.size(); ++s)
        {
            const auto& track = *set.tracks[s];
            const auto left = track.frames - start;
            if (left <= 0 || track.channels.empty())
                continue;
            auto& stem = stems[s];
            stem.left = track.channels.front().data() + start;
            stem.right = track.channels[std::min<size_t>(1, track.channels.size() - 1)].data() + start;
            stem.frames = (int)std::min<juce::int64>(left, count);
            stem.gain = gains[s].load();
        }
    spatial->render(stems, {start, seekCount}, heard && previewSwitch.load(), *info.buffer, info.startSample, count);
}

// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "TrackAudio.h"

#include <a3t/Model.h>
#include <juce_audio_basics/juce_audio_basics.h>

#include <array>
#include <atomic>
#include <cstdint>
#include <memory>
#include <vector>

class SpatialPreview;

// What a set of sources is: the stems (each its own track) or the original (one track).
enum class SourceKind
{
    original,
    stems
};

// Plays decoded tracks together: the stems summed, or the original alone, into a stereo output
// (a mono source goes to both sides). With a 3D preview attached and on, a set of at most four stems
// is heard through it (binaural, SpatialPreview) instead of the plain sum; on the phones the original
// always plays plain. On speakers (SpatialPreview::setSpeakers) the output has as many channels as
// the device opened and the preview turns all of them into the layout's outputs, the original and
// the 3D-off sum at the front. The message thread sets sources, gains, the preview switch and the position; the audio
// thread reads them without locks or allocation. Silence when paused or past the end; at the end it
// stops by itself. While paused the preview's shots are told the player stands, as a deck's are.
class PlaybackEngine : public juce::AudioSource
{
public:
    static constexpr int maxSources = a3t::maxAudioTracks;

    PlaybackEngine();
    ~PlaybackEngine() override;

    // Replaces what plays; the position stays (the Stem/Original switch). At most maxSources.
    void setSources(std::vector<std::shared_ptr<const TrackAudio>>, SourceKind = SourceKind::original);
    // Before the audio is prepared, once: the preview the stems play through. It must outlive the
    // engine's audio; none: always the plain sum.
    void attachPreview(SpatialPreview*);
    SpatialPreview* preview() const { return spatial; }
    // The 3D preview switch (default on): off, the stems play as the plain sum.
    void setPreviewOn(bool on) { previewSwitch.store(on); }
    bool previewOn() const { return previewSwitch.load(); }
    // Whether the preview applies to what plays now: attached, and a set of one to four stems.
    bool previewApplies() const;
    // Whether what plays now is heard through the preview: it applies, it is on and prepared.
    bool previewHeard() const;
    void setGain(int source, float gain);
    int sourceCount() const;
    juce::int64 lengthFrames() const;
    // Drops the replaced sets no one but the engine holds any more; called on the message thread
    // (a timer), so a set the audio thread still reads is kept until the next call.
    void releaseRetired();

    void play();
    void pause();
    bool playing() const { return isPlaying.load(); }
    // Clamped to [0, the longest source]. Every seek is counted (seekCount), so the preview's shots
    // tell a jump from playing over (EventScheduler).
    void seekFrames(juce::int64);
    juce::int64 positionFrames() const { return position.load(); }
    std::uint32_t seekCount() const { return seeks.load(); }

    void prepareToPlay(int samplesPerBlockExpected, double sampleRate) override;
    void releaseResources() override;
    void getNextAudioBlock(const juce::AudioSourceChannelInfo&) override;

private:
    struct SourceSet
    {
        std::vector<std::shared_ptr<const TrackAudio>> tracks;
        juce::int64 frames = 0; // the longest
        SourceKind kind = SourceKind::original;
    };

    static bool spatialSet(const SourceSet&);
    void renderPreview(const SourceSet&, juce::int64 start, std::uint32_t seekCount, int count,
                       const juce::AudioSourceChannelInfo&);

    std::shared_ptr<const SourceSet> current; // std::atomic_load / std::atomic_store only
    // Sets the audio thread may still hold: kept here so the last reference is never dropped there.
    std::vector<std::shared_ptr<const SourceSet>> retired;
    std::array<std::atomic<float>, maxSources> gains;
    std::atomic<juce::int64> position{0};
    std::atomic<std::uint32_t> seeks{0};
    std::atomic<bool> isPlaying{false};
    std::atomic<bool> previewSwitch{true};
    SpatialPreview* spatial = nullptr;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(PlaybackEngine)
};

// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "LoadedTrack.h"
#include "PlaybackEngine.h"
#include "SpatialPreview.h"
#include "StripModel.h"

#include <juce_events/juce_events.h>

#include <atomic>
#include <functional>
#include <memory>
#include <thread>

// The open track and what plays it. Loading (read the file, compute a missing waveform in memory,
// decode the active mode's tracks) runs on a worker thread; results reach the message thread by
// callAsync. Only the active mode's tracks are held: a mode switch decodes the other set while the
// first keeps playing, swaps them at the same position and drops the first. Opening another file
// cancels a load; a cancelled job never reports. Destroying the session cancels and joins.
// The stems play through the 3D preview (SpatialPreview), made here once and attached to the engine.
// All public calls are for the message thread.
class EditorSession
{
public:
    using Done = std::function<void(const juce::String& error)>; // empty error: done

    EditorSession();
    ~EditorSession();

    void open(const juce::File&, Done);
    void cancel();
    bool loading() const { return jobKind == JobKind::load; }

    // The mode the user chose; it plays once its tracks are decoded (playingMode()). A track without
    // stems (an original-only one) is always in original mode; the choice is kept for the next track.
    StripMode mode() const { return current != nullptr && !current->hasStems() ? StripMode::original : requestedMode; }
    StripMode playingMode() const { return activeMode; }
    void setMode(StripMode, Done = {});

    PlaybackEngine& engine() { return playback; }
    // The 3D preview the stems play through (attached to the engine); null when IEM refused it, with
    // the reason in previewProblem(). The shown track's grid is handed to it on every load.
    SpatialPreview* preview() { return spatial.get(); }
    const juce::String& previewProblem() const { return spatialProblem; }
    std::shared_ptr<const LoadedTrack> track() const { return current; }

    // What the worker is doing, for the status line.
    std::function<void(const juce::String&)> onProgress;

private:
    enum class JobKind
    {
        none,
        load,
        mode
    };

    struct Job;
    using Post = std::function<void(std::function<void(EditorSession&)>)>;

    void start(JobKind, std::function<void(const std::atomic<bool>& cancel, const Post& post)> work);
    void stopJob();
    void decodeMode(StripMode, Done);

    // Before the engine, which holds it: destroyed after it.
    std::unique_ptr<SpatialPreview> spatial;
    juce::String spatialProblem;
    PlaybackEngine playback;
    std::shared_ptr<const LoadedTrack> current;
    StripMode requestedMode = StripMode::stems;
    StripMode activeMode = StripMode::stems;
    std::unique_ptr<Job> job;
    JobKind jobKind = JobKind::none;
    int generation = 0;
    Done pendingModeDone; // a mode chosen while loading reports once the load applied it

    JUCE_DECLARE_WEAK_REFERENCEABLE(EditorSession)
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(EditorSession)
};

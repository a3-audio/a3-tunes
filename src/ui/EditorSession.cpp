// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "EditorSession.h"

#include "TrackAudio.h"

#include <A3tAdapter.h>
#include <A3mkvWaveform.h>
#include <WaveformPeaks.h>

struct EditorSession::Job
{
    std::atomic<bool> cancel{false};
    std::thread thread;
};

namespace
{
std::function<void(int, int)> decodeProgress(const std::function<void(juce::String)>& say, StripMode mode,
                                             const juce::File& file)
{
    return [say, mode, file](int done, int total) {
        say("Decoding the " + modeName(mode) + " of " + file.getFileName() + ": track " + juce::String(done + 1)
            + " of " + juce::String(total));
    };
}

SourceKind sourceKindOf(StripMode mode)
{
    return mode == StripMode::stems ? SourceKind::stems : SourceKind::original;
}
} // namespace

EditorSession::EditorSession()
{
    spatial = SpatialPreview::create(spatialProblem);
    if (spatial != nullptr)
        playback.attachPreview(spatial.get());
}

EditorSession::~EditorSession()
{
    stopJob();
}

void EditorSession::stopJob()
{
    ++generation; // whatever the old job still posts is stale from here on
    if (job != nullptr)
    {
        job->cancel.store(true);
        if (job->thread.joinable())
            job->thread.join();
        job.reset();
    }
    jobKind = JobKind::none;
}

void EditorSession::cancel()
{
    stopJob();
    pendingModeDone = nullptr;
}

void EditorSession::start(JobKind kind, std::function<void(const std::atomic<bool>&, const Post&)> work)
{
    stopJob();
    jobKind = kind;
    const auto ticket = generation;
    // Made here, on the message thread; the worker only copies it.
    juce::WeakReference<EditorSession> self(this);
    Post post = [self, ticket](std::function<void(EditorSession&)> deliver) {
        juce::MessageManager::callAsync([self, ticket, deliver = std::move(deliver)] {
            if (auto* session = self.get(); session != nullptr && session->generation == ticket)
                deliver(*session);
        });
    };
    job = std::make_unique<Job>();
    auto* cancelFlag = &job->cancel; // the job outlives its thread: stopJob joins before freeing it
    job->thread = std::thread([work = std::move(work), cancelFlag, post] { work(*cancelFlag, post); });
}

void EditorSession::open(const juce::File& file, Done done)
{
    const auto chosen = requestedMode;
    start(JobKind::load, [file, chosen, done](const std::atomic<bool>& cancelled, const Post& post) {
        const std::function<void(juce::String)> say = [&post](juce::String text) {
            post([text](EditorSession& s) {
                if (s.onProgress)
                    s.onProgress(text);
            });
        };
        const auto fail = [&post, done](juce::String error) {
            post([done, error](EditorSession& s) {
                s.jobKind = JobKind::none;
                if (done)
                    done(error);
                if (s.current != nullptr && s.mode() != s.activeMode)
                    s.decodeMode(s.mode(), std::exchange(s.pendingModeDone, nullptr));
            });
        };

        say("Reading " + file.getFileName());
        const auto loaded = loadTrack(file);
        if (loaded.track == nullptr)
            return fail(loaded.error);

        auto track = std::make_shared<LoadedTrack>(*loaded.track);
        // Stems mode on a track without stems decodes no rows: a load with nothing to play.
        const auto mode = track->hasStems() ? chosen : StripMode::original;
        if (!track->waveform)
        {
            // The file stays as it is: the waveform lives in memory for this session only.
            const auto computed = computeA3mkvWaveform(
                file, track->open.layout, defaultColumnsPerSecond, [&cancelled] { return cancelled.load(); },
                [&say, &file](int t, int tracks) {
                    say("Computing the waveform of " + file.getFileName() + ": track " + juce::String(t + 1) + " of "
                        + juce::String(tracks));
                });
            if (computed.outcome == ComputedWaveform::Outcome::interrupted)
                return;
            track->waveform = computed.waveform; // none when unreadable: the strip says "no waveform"
        }
        if (cancelled.load())
            return;

        juce::String error;
        auto sources = decodeTrackSet(file, rowsFor(mode, track->audioTracks()), cancelled, error,
                                      decodeProgress(say, mode, file));
        if (cancelled.load())
            return;
        if (sources.empty() && error.isNotEmpty())
            return fail(error);

        std::shared_ptr<const LoadedTrack> ready = std::move(track);
        post([ready, sources, mode, done](EditorSession& s) {
            s.jobKind = JobKind::none;
            s.playback.pause();
            s.playback.setSources(sources, sourceKindOf(mode));
            s.playback.seekFrames(0);
            if (s.spatial != nullptr)
                s.spatial->setGrid(a3tadapter::gridFrom(ready->open.data.analysis));
            s.playback.releaseRetired();
            s.current = ready;
            s.activeMode = mode;
            if (done)
                done({});
            if (s.mode() != s.activeMode)
                s.decodeMode(s.mode(), std::exchange(s.pendingModeDone, nullptr));
            else if (auto pending = std::exchange(s.pendingModeDone, nullptr))
                pending({});
        });
    });
}

void EditorSession::setMode(StripMode mode, Done done)
{
    requestedMode = mode;
    if (jobKind == JobKind::load || current == nullptr)
    {
        pendingModeDone = std::move(done);
        return;
    }
    if (!current->hasStems() && mode == StripMode::stems)
    {
        if (done)
            done("this track is original only: it has no stems");
        return;
    }
    if (mode == activeMode)
    {
        if (jobKind == JobKind::mode)
            stopJob(); // the other set was still decoding: what plays stays
        if (done)
            done({});
        return;
    }
    decodeMode(mode, std::move(done));
}

void EditorSession::decodeMode(StripMode mode, Done done)
{
    const auto track = current;
    start(JobKind::mode, [track, mode, done](const std::atomic<bool>& cancelled, const Post& post) {
        const std::function<void(juce::String)> say = [&post](juce::String text) {
            post([text](EditorSession& s) {
                if (s.onProgress)
                    s.onProgress(text);
            });
        };
        juce::String error;
        auto sources = decodeTrackSet(track->file, rowsFor(mode, track->audioTracks()), cancelled, error,
                                      decodeProgress(say, mode, track->file));
        if (cancelled.load())
            return;
        post([sources, mode, done, error](EditorSession& s) {
            s.jobKind = JobKind::none;
            if (sources.empty() && error.isNotEmpty())
            {
                s.requestedMode = s.activeMode; // the old set still plays
                if (done)
                    done(error);
                return;
            }
            s.playback.setSources(sources, sourceKindOf(mode)); // same position: the switch is seamless
            s.playback.releaseRetired();
            s.activeMode = mode;
            if (done)
                done({});
        });
    });
}

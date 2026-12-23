// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "EditorSession.h"

#include "DeckSets.h"

#include <A3mkvWaveform.h>
#include <a3t/Writer.h>
#include <WaveformPeaks.h>

struct EditorSession::Job
{
    std::atomic<bool> cancel{false};
    std::thread thread;
};

EditorSession::EditorSession(const juce::File& analysisCacheFile) : engine(analysisCacheFile) {}

EditorSession::~EditorSession()
{
    stopJob();
}

StripMode EditorSession::modeFor(int deck) const
{
    const auto& slot = slots[(size_t)deck];
    if (slot.ownMode)
        return slot.activeMode;
    const auto& held = slot.track;
    return held != nullptr ? playableMode(*held, requestedMode) : requestedMode;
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

void EditorSession::cancelStemsLoad()
{
    if (jobKind == JobKind::stemsLoad)
        stopJob();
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

// The deck stands, takes the set and starts at the beginning; an error, and the deck as it was.
juce::String EditorSession::loadDeck(int deck, const std::shared_ptr<const LoadedTrack>& track, StripMode mode)
{
    engine.deck(deck).player().pause();
    if (auto error = engine.load(deck, stemSetFor(*track, mode)); error.isNotEmpty())
        return error;
    engine.deck(deck).player().setPosition(0.0);
    engine.releaseRetired();
    slots[(size_t)deck] = {track, mode, false};
    return {};
}

void EditorSession::open(const juce::File& file, Done done)
{
    openInto(transport().selected(), file, std::move(done));
}

namespace
{
// What the load computed and the file lacks, the file is given: the next load reads it instead of decoding five tracks
// (9 s for a ten minute track). Only a file Tunes may change: an .a3mkv that is still as it was opened, not read-only,
// without a rig sidecar (that track stays as the rig has it). Anything else, or a failure, only says so: the track plays
// with the waveform it has in memory. On success the track carries the file's new stamp, or the next save would be refused.
void storeWaveform(LoadedTrack& track, const std::function<void(juce::String)>& say)
{
    const auto& file = track.file;
    const auto notStored = [&say](const juce::String& why) { say("Waveform not stored: " + why); };
    if (track.open.status != a3t::Status::ok)
        return;
    if (track.sidecar.state != RigSidecar::State::none)
        return notStored("the rig has edits for this track in a sidecar");
    if (!file.hasWriteAccess())
        return notStored("the file cannot be written");
    if (stampOf(file) != track.stamp)
        return notStored("the file changed on disk since it was opened");

    say("Storing the waveform in " + file.getFileName());
    a3t::AnalysisAttachments analysis;
    analysis.waveform = track.waveform;
    if (const auto written = a3t::addAttachments(file, analysis); !written.ok)
        return notStored(written.error);
    track.open.data = a3t::openTrack(file).data;
    track.stamp = stampOf(file);
}
} // namespace

void EditorSession::openInto(int deck, const juce::File& file, Done done, std::function<bool()> stillWanted)
{
    load(JobKind::load, {deck, file, std::move(stillWanted), std::move(done)});
}

void EditorSession::openStemsInto(int deck, const juce::File& file, std::function<bool()> stillWanted, Done done)
{
    load(JobKind::stemsLoad, {deck, file, std::move(stillWanted), std::move(done)});
}

void EditorSession::load(JobKind kind, Request request)
{
    start(kind, [kind, request, file = request.file, done = request.done](const std::atomic<bool>& cancelled, const Post& post) {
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
                if (auto pending = std::exchange(s.pendingModeDone, nullptr))
                    pending({});
            });
        };

        say("Reading " + file.getFileName());
        const auto loaded = loadTrack(file);
        if (loaded.track == nullptr)
            return fail(loaded.error);

        auto track = std::make_shared<LoadedTrack>(*loaded.track);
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
            if (track->waveform)
                storeWaveform(*track, say);
        }
        if (cancelled.load())
            return;
        track->levels = handoverLevelsOf(*track);

        std::shared_ptr<const LoadedTrack> ready = std::move(track);
        post([ready, kind, request, done](EditorSession& s) {
            s.jobKind = JobKind::none;
            if (request.stillWanted && !request.stillWanted())
            {
                if (auto pending = std::exchange(s.pendingModeDone, nullptr)) // chosen while loading: the old track's now
                    s.setMode(s.requestedMode, std::move(pending));
                return;
            }
            // The mode chosen by now (also while loading), as far as the track has it (playableMode).
            const auto ownMode = kind == JobKind::stemsLoad;
            const auto mode = playableMode(*ready, ownMode ? StripMode::stems : s.requestedMode);
            const auto error = s.loadDeck(request.deck, ready, mode);
            if (error.isEmpty())
                s.slots[(size_t)request.deck].ownMode = ownMode;
            if (done)
                done(error);
            if (auto pending = std::exchange(s.pendingModeDone, nullptr))
                pending(error);
        });
    });
}

bool EditorSession::updateTrack(int deck, std::shared_ptr<const LoadedTrack> track)
{
    if (deck < 0 || deck >= DeckEngine::decks || track == nullptr)
        return false;
    auto& slot = slots[(size_t)deck];
    if (slot.track == nullptr || slot.track->file != track->file)
        return false;
    slot.track = std::move(track);
    return true;
}

void EditorSession::setMode(StripMode mode, Done done)
{
    requestedMode = mode;
    const auto deck = transport().selected();
    auto& slot = slots[(size_t)deck];
    if (jobKind == JobKind::load || slot.track == nullptr)
    {
        pendingModeDone = std::move(done);
        return;
    }
    if (!slot.track->hasStems() && mode == StripMode::stems)
    {
        if (done)
            done("this track is original only: it has no stems");
        return;
    }
    if (!slot.track->hasOriginal() && mode == StripMode::original)
    {
        if (done)
            done("this track has no original: it was built from its stems, which play");
        return;
    }
    slot.ownMode = false; // the user chose for this track now
    if (mode == slot.activeMode)
    {
        if (done)
            done({});
        return;
    }

    // Through a device the deck switches sets at the frame that plays, crossfaded: no gap, the position, loop, cue
    // and grid stay, and its events were not reloaded. Without one no block would take the switch: it reloads.
    if (engine.prepared() && !slot.track->originalOnly())
    {
        engine.releaseRetired(); // the last switch's faded set: a switch waits until it is freed
        if (const auto error = engine.switchSet(deck, stemSetFor(*slot.track, mode)); error.isEmpty())
        {
            slot.activeMode = mode;
            if (done)
                done({});
            return;
        }
    }

    // The same position, playing on if it played: the deck is silent while the new set decodes.
    const auto position = deckTransport.positionFrames();
    const auto wasPlaying = deckTransport.playing();
    if (const auto error = loadDeck(deck, slot.track, mode); error.isNotEmpty())
    {
        requestedMode = slot.activeMode; // the old set still plays
        if (done)
            done(error);
        return;
    }
    deckTransport.seekFrames(position);
    if (wasPlaying)
        deckTransport.play();
    if (onDeckReloaded)
        onDeckReloaded(deck);
    if (done)
        done({});
}

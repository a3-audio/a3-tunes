// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "AddWaveform.h"

#include "A3mkvWaveform.h"

#include <a3t/Reader.h>
#include <a3t/Writer.h>

#include <cmath>
#include <ostream>

namespace
{
WaveformFileResult result(WaveformOutcome outcome, const juce::String& detail = {})
{
    return {outcome, detail};
}

// What a file must be for this command: a readable a3t file, whole and of a format this build knows.
juce::String whyNotUsable(const a3t::OpenResult& opened)
{
    switch (opened.status)
    {
        case a3t::Status::ok: break;
        case a3t::Status::damaged: return "damaged (a3t.json is missing or unreadable)";
        case a3t::Status::newer: return "written by a newer format than this build reads";
        case a3t::Status::none: return opened.error.isNotEmpty() ? opened.error : juce::String("not a readable .a3mkv with audio");
    }
    if (opened.layout.audioTracks < 1 || opened.layout.sampleRate <= 0 || opened.layout.lengthFrames <= 0)
        return "no audio";
    if (opened.layout.audioTracks > a3t::maxAudioTracks)
        return "more audio tracks than the format allows";
    if ((double)opened.layout.lengthFrames / opened.layout.sampleRate > maxWaveformSeconds)
        return "longer than " + juce::String(maxWaveformSeconds / 3600) + " hours";
    return {};
}

juce::String describe(const a3t::Waveform& waveform)
{
    return juce::String(waveform.tracks) + " tracks x " + juce::String(waveform.columns()) + " columns";
}
} // namespace

WaveformFileResult addWaveformToFile(const juce::File& file, int columnsPerSecond, bool dryRun,
                                     const std::function<bool()>& cancelled)
{
    if (!file.existsAsFile())
        return result(WaveformOutcome::refused, "not a file");
    const auto opened = a3t::openTrack(file);
    if (const auto why = whyNotUsable(opened); why.isNotEmpty())
        return result(WaveformOutcome::refused, why);
    if (a3t::readWaveform(file).has_value())
        return result(WaveformOutcome::skipped, "already has a waveform");

    const auto computed = computeA3mkvWaveform(file, opened.layout, columnsPerSecond, cancelled);
    switch (computed.outcome)
    {
        case ComputedWaveform::Outcome::done: break;
        case ComputedWaveform::Outcome::interrupted: return result(WaveformOutcome::interrupted);
        case ComputedWaveform::Outcome::unreadable: return result(WaveformOutcome::refused, computed.problem);
    }
    const auto& waveform = *computed.waveform;
    if (dryRun)
        return result(WaveformOutcome::wouldAdd, describe(waveform));
    if (cancelled())
        return result(WaveformOutcome::interrupted);

    a3t::AnalysisAttachments attachments;
    attachments.waveform = waveform;
    if (const auto written = a3t::addAttachments(file, attachments); !written.ok)
        return result(WaveformOutcome::failed, written.error);
    if (const auto verified = a3t::verifyTrack(file); !verified.ok)
        return result(WaveformOutcome::failed, "written, but verify says: " + verified.error);
    return result(WaveformOutcome::added, describe(waveform));
}

juce::Array<juce::File> findA3mkvFiles(const juce::File& directory)
{
    auto found = directory.findChildFiles(juce::File::findFiles, true, "*.a3mkv", juce::File::FollowSymlinks::no);
    for (int i = found.size(); --i >= 0;)
        if (found.getReference(i).isSymbolicLink())
            found.remove(i);
    std::sort(found.begin(), found.end(), [](const juce::File& a, const juce::File& b) {
        return a.getFullPathName() < b.getFullPathName();
    });
    return found;
}

namespace
{
const char* wordFor(WaveformOutcome outcome)
{
    switch (outcome)
    {
        case WaveformOutcome::added: return "ok";
        case WaveformOutcome::wouldAdd: return "would add";
        case WaveformOutcome::skipped: return "skipped";
        case WaveformOutcome::refused: return "refused";
        case WaveformOutcome::failed: return "failed";
        case WaveformOutcome::interrupted: return "interrupted";
    }
    return "";
}

struct Counts
{
    int added = 0, wouldAdd = 0, skipped = 0, refused = 0, failed = 0, interrupted = 0;

    void count(WaveformOutcome outcome)
    {
        switch (outcome)
        {
            case WaveformOutcome::added: ++added; break;
            case WaveformOutcome::wouldAdd: ++wouldAdd; break;
            case WaveformOutcome::skipped: ++skipped; break;
            case WaveformOutcome::refused: ++refused; break;
            case WaveformOutcome::failed: ++failed; break;
            case WaveformOutcome::interrupted: ++interrupted; break;
        }
    }
    bool clean() const { return refused == 0 && failed == 0 && interrupted == 0; }
};
} // namespace

int addWaveform(const AddWaveformOptions& options, const std::function<bool()>& cancelled, std::ostream& out,
                std::ostream& err)
{
    constexpr int exitOk = 0, exitFailure = 2;
    juce::Array<juce::File> files;
    if (options.target.isDirectory())
    {
        files = findA3mkvFiles(options.target);
        if (files.size() > maxWaveformFiles)
        {
            err << "a3tunes add-waveform: more than " << maxWaveformFiles << " .a3mkv files under "
                << options.target.getFullPathName() << "; run it on a smaller folder\n";
            return exitFailure;
        }
    }
    else if (options.target.existsAsFile())
        files.add(options.target);
    else
    {
        err << "a3tunes add-waveform: " << options.target.getFullPathName() << " is neither a file nor a folder\n";
        return exitFailure;
    }

    Counts counts;
    for (const auto& file : files)
    {
        const auto outcome = cancelled() ? WaveformFileResult{WaveformOutcome::interrupted, "stopped before this file"}
                                         : addWaveformToFile(file, options.columnsPerSecond, options.dryRun, cancelled);
        counts.count(outcome.outcome);
        out << wordFor(outcome.outcome) << "  " << file.getFullPathName();
        if (outcome.detail.isNotEmpty())
            out << "  (" << outcome.detail << ")";
        out << "\n";
        out.flush();
        if (outcome.outcome == WaveformOutcome::interrupted)
            break;
    }

    out << (options.dryRun ? counts.wouldAdd : counts.added) << (options.dryRun ? " would be added, " : " added, ")
        << counts.skipped << " skipped, " << counts.refused << " refused, " << counts.failed << " failed"
        << (counts.interrupted > 0 ? ", interrupted" : "") << "\n";
    return counts.clean() ? exitOk : exitFailure;
}

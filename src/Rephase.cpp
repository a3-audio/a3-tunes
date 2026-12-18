// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "Rephase.h"

#include "AddWaveform.h"
#include "GridEdit.h"

#include <a3t/Reader.h>
#include <a3t/Writer.h>

#include <cmath>
#include <ostream>

namespace
{
RephaseFileResult result(RephaseOutcome outcome, double firstBeat, const juce::String& detail = {})
{
    return {outcome, firstBeat, detail};
}

const char* wordFor(RephaseOutcome outcome)
{
    switch (outcome)
    {
        case RephaseOutcome::moved: return "moved";
        case RephaseOutcome::wouldMove: return "would move";
        case RephaseOutcome::unchanged: return "unchanged";
        case RephaseOutcome::skipped: return "skipped";
        case RephaseOutcome::refused: return "refused";
        case RephaseOutcome::failed: return "failed";
    }
    return "";
}
} // namespace

RephaseFileResult rephaseFile(const juce::File& file, bool write)
{
    const auto opened = a3t::openTrack(file);
    if (opened.status != a3t::Status::ok)
        return result(RephaseOutcome::refused, 0.0, opened.error.isNotEmpty() ? opened.error : juce::String("not a readable .a3mkv"));
    const auto& stored = opened.data.analysis.grid;
    if (!stored || !(stored->bpm > 0.0))
        return result(RephaseOutcome::refused, 0.0, "no beat grid stored in the file");
    if (stored->corrected)
        return result(RephaseOutcome::skipped, stored->firstBeat, "corrected by hand");

    const auto next = GridEdit::normalised({stored->bpm, stored->firstBeat}).firstBeat;
    if (std::abs(next - stored->firstBeat) < 1e-6)
        return result(RephaseOutcome::unchanged, stored->firstBeat);

    const auto detail = "first beat " + juce::String(stored->firstBeat, 3) + " s -> " + juce::String(next, 3) + " s, "
                        + juce::String((int)opened.data.events.size()) + " events in the file move with it";
    if (!write)
        return result(RephaseOutcome::wouldMove, next, detail);

    auto data = opened.data;
    data.analysis.grid->firstBeat = next;
    data.revision = opened.data.revision + 1;
    if (const auto written = a3t::rewriteMetadata(file, data); !written.ok)
        return result(RephaseOutcome::failed, stored->firstBeat, written.error);
    return result(RephaseOutcome::moved, next, detail);
}

int rephase(const RephaseOptions& options, const std::function<bool()>& cancelled, std::ostream& out, std::ostream& err)
{
    constexpr int exitOk = 0, exitFailure = 2;
    juce::Array<juce::File> files;
    if (options.target.isDirectory())
        files = findA3mkvFiles(options.target);
    else if (options.target.existsAsFile())
        files.add(options.target);
    else
    {
        err << "a3tunes rephase: " << options.target.getFullPathName() << " is neither a file nor a folder\n";
        return exitFailure;
    }

    int moved = 0, unchanged = 0, skipped = 0, refused = 0, failed = 0;
    bool interrupted = false;
    for (const auto& file : files)
    {
        if (cancelled())
        {
            interrupted = true;
            break;
        }
        const auto outcome = rephaseFile(file, options.write);
        switch (outcome.outcome)
        {
            case RephaseOutcome::moved:
            case RephaseOutcome::wouldMove: ++moved; break;
            case RephaseOutcome::unchanged: ++unchanged; break;
            case RephaseOutcome::skipped: ++skipped; break;
            case RephaseOutcome::refused: ++refused; break;
            case RephaseOutcome::failed: ++failed; break;
        }
        out << wordFor(outcome.outcome) << "  " << file.getFullPathName();
        if (outcome.detail.isNotEmpty())
            out << "  (" << outcome.detail << ")";
        out << "\n";
        out.flush();
    }
    out << moved << (options.write ? " moved, " : " would move, ") << unchanged << " unchanged, " << skipped
        << " skipped, " << refused << " refused, " << failed << " failed" << (interrupted ? ", interrupted" : "") << "\n";
    return refused == 0 && failed == 0 && !interrupted ? exitOk : exitFailure;
}

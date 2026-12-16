// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "AddSections.h"

#include "AddWaveform.h"
#include "Analysis.h"
#include "A3mkvInfo.h"
#include "SectionAnalysis.h"
#include "StemSet.h"

#include <a3t/Attachments.h>
#include <a3t/Reader.h>
#include <a3t/Writer.h>

#include <ostream>

namespace
{
SectionsFileResult result(SectionsOutcome outcome, const juce::String& detail = {})
{
    return {outcome, detail};
}

StemSet stemSetOf(const juce::File& file, const A3mkvInfo& info)
{
    StemSet set;
    set.a3mkv = true;
    set.name = info.title;
    set.files.fill(file);
    set.stemNames = info.stemNames;
    set.lengthSeconds = info.lengthSeconds;
    return set;
}

const char* wordFor(SectionsOutcome outcome)
{
    switch (outcome)
    {
        case SectionsOutcome::added: return "ok";
        case SectionsOutcome::wouldAdd: return "would add";
        case SectionsOutcome::skipped: return "skipped";
        case SectionsOutcome::refused: return "refused";
        case SectionsOutcome::failed: return "failed";
        case SectionsOutcome::interrupted: return "interrupted";
    }
    return "";
}
} // namespace

SectionsFileResult addSectionsToFile(const juce::File& file, bool dryRun, const std::function<bool()>& cancelled)
{
    if (!file.existsAsFile())
        return result(SectionsOutcome::refused, "not a file");
    const auto opened = a3t::openTrack(file);
    if (opened.status != a3t::Status::ok)
        return result(SectionsOutcome::refused, opened.error.isNotEmpty() ? opened.error : juce::String("not a readable .a3mkv"));
    if (a3t::readSectionFeatures(file).has_value())
        return result(SectionsOutcome::skipped, "already has section features");

    const auto info = readA3mkvInfo(file);
    if (!info.fiveTrack)
        return result(SectionsOutcome::refused, "not a five-track file (original and four stems)");
    const auto& stored = opened.data.analysis.grid;
    if (!stored || stored->bpm <= 0.0)
        return result(SectionsOutcome::refused, "no beat grid stored in the file");

    BeatGrid grid;
    grid.bpm = stored->bpm;
    grid.firstBeat = stored->firstBeat;

    juce::AudioFormatManager formats;
    formats.registerBasicFormats();
    const auto features = SectionAnalysis::analyse(stemSetOf(file, info), formats, grid, cancelled);
    if (cancelled())
        return result(SectionsOutcome::interrupted);
    if (!features)
        return result(SectionsOutcome::refused, "the section analysis failed on the stems");

    const auto converted = toSectionFeatures(*features);
    const auto detail = juce::String(converted.frames()) + " frames";
    if (dryRun)
        return result(SectionsOutcome::wouldAdd, detail);

    a3t::AnalysisAttachments attachments;
    attachments.sections = converted;
    if (const auto written = a3t::addAttachments(file, attachments); !written.ok)
        return result(SectionsOutcome::failed, written.error);
    if (const auto verified = a3t::verifyTrack(file); !verified.ok)
        return result(SectionsOutcome::failed, "written, but verify says: " + verified.error);
    return result(SectionsOutcome::added, detail);
}

int addSections(const AddSectionsOptions& options, const std::function<bool()>& cancelled, std::ostream& out,
                std::ostream& err)
{
    constexpr int exitOk = 0, exitFailure = 2;
    juce::Array<juce::File> files;
    if (options.target.isDirectory())
        files = findA3mkvFiles(options.target);
    else if (options.target.existsAsFile())
        files.add(options.target);
    else
    {
        err << "a3tunes add-sections: " << options.target.getFullPathName() << " is neither a file nor a folder\n";
        return exitFailure;
    }

    int added = 0, wouldAdd = 0, skipped = 0, refused = 0, failed = 0;
    bool interrupted = false;
    for (const auto& file : files)
    {
        const auto outcome = cancelled() ? SectionsFileResult{SectionsOutcome::interrupted, "stopped before this file"}
                                         : addSectionsToFile(file, options.dryRun, cancelled);
        switch (outcome.outcome)
        {
            case SectionsOutcome::added: ++added; break;
            case SectionsOutcome::wouldAdd: ++wouldAdd; break;
            case SectionsOutcome::skipped: ++skipped; break;
            case SectionsOutcome::refused: ++refused; break;
            case SectionsOutcome::failed: ++failed; break;
            case SectionsOutcome::interrupted: interrupted = true; break;
        }
        out << wordFor(outcome.outcome) << "  " << file.getFullPathName();
        if (outcome.detail.isNotEmpty())
            out << "  (" << outcome.detail << ")";
        out << "\n";
        out.flush();
        if (interrupted)
            break;
    }
    out << (options.dryRun ? wouldAdd : added) << (options.dryRun ? " would be added, " : " added, ") << skipped
        << " skipped, " << refused << " refused, " << failed << " failed" << (interrupted ? ", interrupted" : "") << "\n";
    return refused == 0 && failed == 0 && !interrupted ? exitOk : exitFailure;
}

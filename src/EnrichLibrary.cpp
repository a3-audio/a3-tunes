// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "EnrichLibrary.h"

#include "AddWaveform.h"

#include <a3t/Reader.h>
#include <a3t/Writer.h>

#include <ostream>

namespace
{
// Discogs allows about 60 requests a minute with a token.
constexpr int millisecondsBetweenRequests = 1100;

EnrichFileResult result(EnrichOutcome outcome, const juce::String& detail = {})
{
    return {outcome, detail};
}

const char* wordFor(EnrichOutcome outcome)
{
    switch (outcome)
    {
        case EnrichOutcome::filled: return "ok";
        case EnrichOutcome::wouldFill: return "would fill";
        case EnrichOutcome::skipped: return "skipped";
        case EnrichOutcome::nothing: return "nothing found";
        case EnrichOutcome::refused: return "refused";
        case EnrichOutcome::failed: return "failed";
    }
    return "";
}
} // namespace

namespace enrichtrack
{
// "Artist - Title" is how the library names its tracks: without an artist field, what stands before the first " - " is it.
enrichment::TrackIdentity identityOf(const a3t::TrackInfo& track)
{
    auto artist = track.artist.trim();
    auto title = track.title.trim();
    if (artist.isEmpty())
    {
        const auto dash = title.indexOf(" - ");
        if (dash > 0)
        {
            artist = title.substring(0, dash).trim();
            title = title.substring(dash + 3).trim();
        }
    }
    else if (title.startsWithIgnoreCase(artist + " - "))
        title = title.substring(artist.length() + 3).trim();

    enrichment::TrackIdentity identity;
    identity.artist = artist.toStdString();
    identity.title = title.toStdString();
    identity.album = track.album.toStdString();
    identity.label = track.label.toStdString();
    identity.isrc = track.isrc.toStdString();
    identity.year = track.year;
    return identity;
}

enrichment::CurrentFields currentOf(const a3t::TrackInfo& track)
{
    enrichment::CurrentFields have;
    have.genre = track.genre.toStdString();
    have.label = track.label.toStdString();
    have.album = track.album.toStdString();
    have.albumArtist = track.albumArtist.toStdString();
    have.isrc = track.isrc.toStdString();
    have.year = track.year;
    return have;
}

bool apply(a3t::TrackInfo& track, const enrichment::Change& change)
{
    const auto value = juce::String::fromUTF8(change.value.c_str(), (int)change.value.size());
    if (change.field == "genre")
        track.genre = value;
    else if (change.field == "label")
        track.label = value;
    else if (change.field == "album")
        track.album = value;
    else if (change.field == "year")
        track.year = value.getIntValue();
    else if (change.field == "isrc")
        track.isrc = value;
    else
        return false;
    return true;
}
} // namespace enrichtrack

EnrichFileResult enrichFile(const juce::File& file, const std::string& token, HttpTransport& web,
                            const enrichment::Waiter&, bool apply, double minScore)
{
    if (!file.existsAsFile())
        return result(EnrichOutcome::refused, "not a file");
    const auto opened = a3t::openTrack(file);
    if (opened.status != a3t::Status::ok)
        return result(EnrichOutcome::refused, opened.error.isNotEmpty() ? opened.error : juce::String("not a readable .a3mkv"));
    if (opened.data.track.genre.isNotEmpty())
        return result(EnrichOutcome::skipped, "has a genre: " + opened.data.track.genre);

    const auto identity = enrichtrack::identityOf(opened.data.track);
    if (identity.artist.empty() || identity.title.empty())
        return result(EnrichOutcome::skipped, "no artist and title to look up");

    const auto found = enrichment::lookupDiscogs(identity, token, web);
    if (!found.error.empty())
        return result(EnrichOutcome::failed, found.error);
    const auto best = std::find_if(found.candidates.begin(), found.candidates.end(),
                                   [minScore](const enrichment::Candidate& c) { return c.score >= minScore; });
    if (best == found.candidates.end())
        return result(EnrichOutcome::nothing, "no release of " + juce::String(identity.artist));

    // Discogs's "genre" is "Electronic" for nearly everything; the styles (Techno, Acid, ...) are what a DJ filters by.
    auto stylesOnly = best->fields;
    stylesOnly.genres.clear();

    auto data = opened.data;
    juce::String said;
    // `enrich` writes genre, label and year, as it always did.
    for (const auto& change : enrichment::offeredChanges(enrichtrack::currentOf(data.track), stylesOnly))
    {
        if (change.field != "genre" && change.field != "label" && change.field != "year")
            continue;
        enrichtrack::apply(data.track, change);
        said << (said.isEmpty() ? "" : "; ") << change.field << " = " << change.value;
    }
    if (said.isEmpty())
        return result(EnrichOutcome::nothing, "the release has nothing this track lacks");
    said << "  [" << best->summary << "]";
    if (!apply)
        return result(EnrichOutcome::wouldFill, said);

    data.revision = opened.data.revision + 1;
    if (const auto written = a3t::rewriteMetadata(file, data); !written.ok)
        return result(EnrichOutcome::failed, written.error);
    return result(EnrichOutcome::filled, said);
}

int enrichLibrary(const EnrichOptions& options, const std::string& token, HttpTransport& web, const enrichment::Waiter& wait,
                  const std::function<bool()>& cancelled, std::ostream& out, std::ostream& err)
{
    constexpr int exitOk = 0, exitFailure = 2;
    juce::Array<juce::File> files;
    if (options.target.isDirectory())
        files = findA3mkvFiles(options.target);
    else if (options.target.existsAsFile())
        files.add(options.target);
    else
    {
        err << "a3tunes enrich: " << options.target.getFullPathName() << " is neither a file nor a folder\n";
        return exitFailure;
    }

    int filled = 0, wouldFill = 0, skipped = 0, nothing = 0, refused = 0, failed = 0;
    bool asked = false;
    for (const auto& file : files)
    {
        if (cancelled())
            break;
        if (asked)
            wait(millisecondsBetweenRequests);
        const auto outcome = enrichFile(file, token, web, wait, options.apply, options.minScore);
        // A file that was skipped made no request: the next one need not wait.
        asked = outcome.outcome != EnrichOutcome::skipped && outcome.outcome != EnrichOutcome::refused;
        switch (outcome.outcome)
        {
            case EnrichOutcome::filled: ++filled; break;
            case EnrichOutcome::wouldFill: ++wouldFill; break;
            case EnrichOutcome::skipped: ++skipped; break;
            case EnrichOutcome::nothing: ++nothing; break;
            case EnrichOutcome::refused: ++refused; break;
            case EnrichOutcome::failed: ++failed; break;
        }
        out << wordFor(outcome.outcome) << "  " << file.getFullPathName();
        if (outcome.detail.isNotEmpty())
            out << "  (" << outcome.detail << ")";
        out << "\n";
        out.flush();
        if (outcome.outcome == EnrichOutcome::failed && outcome.detail.contains("refused the token"))
            break;
    }
    out << (options.apply ? filled : wouldFill) << (options.apply ? " filled, " : " would be filled, ") << skipped
        << " skipped, " << nothing << " nothing found, " << refused << " refused, " << failed << " failed\n";
    return refused == 0 && failed == 0 ? exitOk : exitFailure;
}

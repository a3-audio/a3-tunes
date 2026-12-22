// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "SetWrite.h"

#include <a3t/Writer.h>

#include <functional>
#include <iosfwd>
#include <optional>

// The steps of a fold that touch the disk, replaceable so a test can make each one fail.
struct FoldSteps
{
    // Always a new file: the way back (keepAWayBack) is a second name of the old one, which an in-place save would change too.
    std::function<a3t::WriteResult(const juce::File&, const a3t::A3tData&)> rewrite = a3t::rewriteMetadataWhole;
    // The same with analysis attachments put in (writeInto with levels: they ride along in the one rewrite).
    std::function<a3t::WriteResult(const juce::File&, const a3t::A3tData&, const a3t::AnalysisAttachments&)> rewriteWith =
        a3t::rewriteMetadataWholeWith;
    // The capped reader, as everything else reads the file.
    std::function<a3t::OpenResult(const juce::File&)> readBack = a3t::openTrack;
    // Out of the library into the cache (a3t::moveIntoCache): a rename, or across file systems a copy that reads back
    // byte for byte before the original goes; never replaces a file there.
    std::function<bool(const juce::File& from, const juce::File& to)> setAside = moveIntoCache;

    static bool moveIntoCache(const juce::File& from, const juce::File& to);
};

// "Fold sidecar into file" without any UI: the FOLD button's route (src/ui/SaveEvents' foldSidecar) and the command
// `a3tunes fold`.
namespace fold
{
enum class Kind
{
    folded,    // the file holds the sidecar; the sidecar is moved to the cache's folded/ (setwrite::setAsideNameFor)
    wouldFold, // a dry run: every check before the first write passed
    nothing,   // no rig sidecar: nothing to fold
    refused,   // left as it was for a reason that is no fault: a sidecar Tunes does not touch, one with keys it cannot
               // carry, a set being written, or a file or sidecar that changed since it was read (or during the fold)
    failed,    // left as it was (or, said so, not even that) because something went wrong: unreadable, a write or
               // read-back that failed, events that break the format
    written    // writeInto: the file holds the change; no sidecar was there and none is made
};

struct Result
{
    Kind kind = Kind::failed;
    juce::String text;   // what happened, a sentence for the window or the command's line
    FileStamp stamp;     // folded: the written file's, for the next save
    juce::File setAside; // folded: where the sidecar went

    bool ok() const { return kind == Kind::folded || kind == Kind::wouldFold || kind == Kind::written; }
};

// What goes into the file besides the sidecar: `data` is the file with the sidecar over it (a3t::overlay), `fileRevision`
// the file's own revision. Puts the events (and whatever else is meant) into `data` with its revision one above
// `fileRevision` (setwrite::putEvents); an error text refuses the fold.
using Change = std::function<juce::String(a3t::A3tData& data, int fileRevision)>;

// The rig's sidecar of `base` (applied) and `change` go into the file as one rewrite, then the file is read back with
// the capped reader and compared; only when it holds what was meant is the sidecar moved out of the library, to
// <cacheDir>/folded/<key>-<name>.folded-<timestamp> (setwrite::setAsideNameFor). Nothing is deleted. On any failure the
// file is put back as it was (from a hard link to it, or a copy where the file system has none, made beside it before
// the rewrite: that second name is gone again after the read-back, or renamed over the file when it is put back) and
// the sidecar stays where it was.
// Refused, with nothing written, unless the sidecar was applied at load and is still those bytes, when the file
// changed since `base` was read, when another writer holds the set's lock, when the file is not the track read, holds
// more than the reader keeps, and when the sidecar holds keys this a3t cannot carry into the file.
// `dryRun`: every check before the first write, without the lock (taking it would create the lock file); nothing is
// written.
Result foldWith(const SaveBase&, const Change&, const FoldSteps& = {}, bool dryRun = false);

// The fold's route for a set without a rig sidecar: `change` goes into the file itself, with the same lock, stamp check,
// way back, rewrite and read back, and no sidecar is made. Refused, with nothing written, when a rig sidecar is beside
// it (or appeared since `base` was read: the rig keeps its changes there, and its sidecar would hide the file's), and as
// foldWith refuses (another writer, a file changed since it was read, another track, more than the reader keeps).
// `levels`: a levels document (a3-analysis' StemLevelsFile.h) measured from the file as `base` read it; it goes in as
// the file's levels.json in the same rewrite and is read back with the change. The stamp check under the lock is what
// makes it the audio measured.
Result writeInto(const SaveBase&, const Change&, const FoldSteps& = {},
                 const std::optional<juce::String>& levels = std::nullopt);

// What Tunes' loader would make of `set` (LoadedTrack's stamp and sidecar), from the files alone; nullopt when it does
// not read as a track.
std::optional<SaveBase> baseOf(const juce::File& set);

// One set from the files alone, as Tunes would load it (the file, the sidecar beside it or naming its uuid): the
// sidecar's overlay events go into the file, no edits of Tunes' own. A set without a sidecar has nothing to fold.
Result foldSet(const juce::File& set, bool dryRun = false, const FoldSteps& = {});

// `a3tunes fold <file-or-dir>... [--dry-run]`: every .a3mkv given or below a given folder, a line each, then the
// counts. Before its sidecar, a set's levels file beside it goes into the file (foldlevels::foldLevels: a line
// "levels ..." for a set that has one, and a second count line). 0 unless a set failed; 2 when one failed, a path is neither an .a3mkv nor a folder, or an option is unknown.
// A refusal for a reason (Kind::refused) is no failure: the set is as it was and is folded on a later run.
int run(const juce::StringArray& args, std::ostream& out, std::ostream& err);
} // namespace fold

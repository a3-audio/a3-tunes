// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "SetWrite.h"

#include <a3t/Writer.h>

#include <functional>

// The steps of a fold that touch the disk, replaceable so a test can make each one fail.
struct FoldSteps
{
    // Always a new file: the way back (keepAWayBack) is a second name of the old one, which an in-place save would change too.
    std::function<a3t::WriteResult(const juce::File&, const a3t::A3tData&)> rewrite = a3t::rewriteMetadataWhole;
    // The capped reader, as everything else reads the file.
    std::function<a3t::OpenResult(const juce::File&)> readBack = a3t::openTrack;
    // A rename that never replaces an existing file.
    std::function<bool(const juce::File& from, const juce::File& to)> setAside = renameWithoutReplacing;

    static bool renameWithoutReplacing(const juce::File& from, const juce::File& to);
};

// "Fold sidecar into file" without any UI: the FOLD button's route (src/ui/SaveEvents' foldSidecar).
namespace fold
{
enum class Kind
{
    folded,    // the file holds the sidecar; the sidecar is renamed to "<name>.folded-<date>-<time>"
    wouldFold, // a dry run: every check before the first write passed
    nothing,   // no rig sidecar: nothing to fold
    refused,   // left as it was for a reason that is no fault: a sidecar Tunes does not touch, one with keys it cannot
               // carry, a set being written, or a file or sidecar that changed since it was read (or during the fold)
    failed     // left as it was (or, said so, not even that) because something went wrong: unreadable, a write or
               // read-back that failed, events that break the format
};

struct Result
{
    Kind kind = Kind::failed;
    juce::String text;   // what happened, a sentence for the window or the command's line
    FileStamp stamp;     // folded: the written file's, for the next save
    juce::File setAside; // folded: where the sidecar went

    bool ok() const { return kind == Kind::folded || kind == Kind::wouldFold; }
};

// What goes into the file besides the sidecar: `data` is the file with the sidecar over it (a3t::overlay), `fileRevision`
// the file's own revision. Puts the events (and whatever else is meant) into `data` with its revision one above
// `fileRevision` (setwrite::putEvents); an error text refuses the fold.
using Change = std::function<juce::String(a3t::A3tData& data, int fileRevision)>;

// The rig's sidecar of `base` (applied) and `change` go into the file as one rewrite, then the file is read back with
// the capped reader and compared; only when it holds what was meant is the sidecar renamed to
// "<name>.folded-<timestamp>" beside it. Nothing is deleted. On any failure the file is put back as it was (from a hard
// link to it, or a copy where the file system has none, made before the rewrite) and the sidecar stays where it was.
// Refused, with nothing written, unless the sidecar was applied at load and is still those bytes, when the file
// changed since `base` was read, when another writer holds the set's lock, when the file is not the track read, holds
// more than the reader keeps, and when the sidecar holds keys this a3t cannot carry into the file.
// `dryRun`: every check before the first write, without the lock (taking it would create the lock file); nothing is
// written.
Result foldWith(const SaveBase&, const Change&, const FoldSteps& = {}, bool dryRun = false);

} // namespace fold

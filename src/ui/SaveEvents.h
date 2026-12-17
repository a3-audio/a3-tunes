// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "HotCues.h"
#include "LoopModel.h"
#include "LoadedTrack.h"
#include "TrackEdit.h"

#include <a3t/Reader.h>
#include <a3t/Writer.h>

#include <functional>
#include <vector>

// What a save needs to know of the file the events were read from.
struct SaveBase
{
    juce::File file;
    FileStamp stamp;            // as read; the file must still be that
    juce::String uuid;
    RigSidecar sidecar;          // as loaded; applied: the shown events include it
};

SaveBase saveBaseOf(const LoadedTrack&);

struct SaveResult
{
    juce::String error; // empty: saved
    FileStamp stamp;    // the written file's, for the next save
    juce::File setAside; // foldSidecar: where the sidecar went

    bool ok() const { return error.isEmpty(); }
};

// Writes `events` into the file in place of its events, by the route `a3t merge` takes
// (a3t::rewriteMetadata): a3t.json is read again from the file itself (without a sidecar), only its
// events change and its revision goes up by one; the audio and the other attachments are copied
// packet for packet into a temporary beside the file, which is verified and renamed over it. On any
// failure the file is untouched and no temporary is left. Refused, before anything is written,
// when the file changed since it was read (another program saved it), the rig has a sidecar beside
// it (shown with the events, or one Tunes does not touch, or one that appeared since), the file is no longer the one read (uuid), it holds more than the
// reader keeps (a save would drop the rest), or the events break the format's rules. The result is
// read back and compared.
// `hotCues`, when given, are the track's hot cue pads: they replace the file's hot cues of slots 0..7
// (HotCues::mergedInto) and every other cue stays as the file holds it. Without them the file's cues
// are not touched.
// `loops`, when given with them, are the pads' loops: they replace the file's loops of slots 0..7
// (LoopModel::mergedInto, named and coloured as their pad's cue); slots 8..15 and memory loops stay as the file
// holds them. Without them the file's loops are not touched.
SaveResult saveEvents(const SaveBase&, std::vector<a3t::Event> events, const HotCues* hotCues = nullptr,
                      const LoopModel* loops = nullptr);

// The STEM and GRID pages' edits (TrackEdit: the track's fields, the stems' labels and colours, the key, tempo
// and grid) into the file by saveEvents' route, with its refusals: a3t.json is read again from the file, only
// those values change (TrackEdit::applyTo; track.tags, the original's, never), the revision goes up by one, audio
// and attachments are copied unchanged, and the result is read back and compared. Refused, with the file
// untouched, when a value breaks the format (a3t::checkValues).
SaveResult saveTrackEdit(const SaveBase&, const TrackEdit&);

// The TAGS page's tap: `myTags` replace the file's track.myTags by saveEvents' route (refusals, revision, read back);
// nothing else changes.
SaveResult saveMyTags(const SaveBase&, const juce::StringArray& myTags);

// The tag editor's rename, merge and delete on one library file: its own myTags (as it holds them now, not as the
// index remembers them) through `rewrite`, written by saveMyTags' route with its refusals (a rig sidecar beside it, a
// damaged file...). `before` gets what the file held (the step's undo). Nothing changes: nothing is written.
SaveResult rewriteMyTags(const juce::File&, const std::function<juce::StringArray(juce::StringArray)>& rewrite,
                         juce::StringArray& before);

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

// What the confirmation of a fold says will happen.
juce::String foldQuestion(const SaveBase&);

// "Fold sidecar into file": the rig's sidecar (its grid and cue corrections and the other sections
// it carries) and `events` (what Tunes shows: the effective events with Tunes' own edits) go into
// the file as one rewrite (rewriteMetadata, as saveEvents), then the file is read back with the
// capped reader and compared; only when it holds what was meant is the sidecar renamed to
// "<name>.folded-<timestamp>" beside it. Nothing is deleted. On any failure the file is put back
// as it was (from a hard link to it, or a copy where the file system has none, made before the
// rewrite) and the sidecar stays where it was. Refused, with nothing written, unless the sidecar
// was applied at load and is still those bytes, and for every reason saveEvents refuses; also when
// the sidecar holds keys this a3t cannot carry into the file.
// `hotCues` and `loops` as saveEvents takes them, over the cues and loops the sidecar's overlay gives.
SaveResult foldSidecar(const SaveBase&, std::vector<a3t::Event> events, const FoldSteps& = {},
                       const HotCues* hotCues = nullptr, const LoopModel* loops = nullptr);

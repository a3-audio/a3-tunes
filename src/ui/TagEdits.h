// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
// The tag editor's logic (mockup tunes-tag-editor-2026-12-17, approved 2026-12-17). Pure, so the CLI's runner tests
// it; the editor and the window only carry it out.
//
// A rename, a merge or a delete changes the vocabulary and every track whose myTags hold the tag: a rename and a
// merge put the new name where the old one stood (once, in the vocabulary's spelling), a delete takes every case of it
// out. A rename to the name of another tag of the same group is a merge, asked first; to one of another group it is
// refused (a name is unique across groups).
#pragma once

#include "Tags.h"

#include <functional>
#include <vector>

namespace tagedit
{
struct Change
{
    enum class Kind
    {
        rename,
        merge,
        remove
    };
    Kind kind = Kind::rename;
    juce::String tag;    // as the vocabulary spells it
    juce::String target; // rename: the new name; merge: the tag it goes into; remove: empty
};

// A track's myTags after `change`; unchanged when it does not hold the tag.
juce::StringArray apply(const Change&, const juce::StringArray& myTags);
bool affects(const Change&, const juce::StringArray& myTags);
// The tracks of `library` (each its myTags) that `change` rewrites, by index.
std::vector<int> affected(const Change&, const std::vector<juce::StringArray>& library);
// The vocabulary's side of `change`; empty: done, else why not (and the vocabulary is unchanged).
juce::String applyTo(tags::Vocabulary&, const Change&);

struct RenamePlan
{
    enum class Kind
    {
        rename,
        merge,     // the name is another tag of the same group: ask, then merge into `target`
        unchanged, // the same name, same case
        refused
    };
    Kind kind = Kind::refused;
    juce::String target; // the trimmed new name, or the tag to merge into
    juce::String why;
};
RenamePlan planRename(const tags::Vocabulary&, const juce::String& tag, const juce::String& newName);

// MERGE INTO …: the other tags of the tag's group, in its manual order.
juce::StringArray mergeTargets(const tags::Vocabulary&, const juce::String& tag);
// DELETE GROUP: a delete of each of its tags.
std::vector<Change> groupRemoval(const tags::Vocabulary&, int group);

// "Found in your library, not yet a tag": the free tags of `library`, not hidden, the most used first (ties: as met),
// each in the first spelling met, with the number of tracks that have it.
struct Found
{
    juce::String tag;
    int tracks = 0;
};
std::vector<Found> librarySuggestions(const tags::Vocabulary&, const std::vector<juce::StringArray>& library);

// A track file's myTags (what it held before a step, for its undo).
struct TrackTags
{
    juce::File file;
    juce::StringArray myTags;
};

// What a step did to the tracks: what each written file held before, and the files that refused ("name: why").
struct WriteReport
{
    std::vector<TrackTags> before;
    juce::StringArray refused;
    juce::String error; // the vocabulary refused the step: nothing was written
};

// The owner's writers: every library track the changes touch rewritten (its own myTags through the changes, in
// order); and the files put back to what they held.
using TrackWriter = std::function<WriteReport(const std::vector<Change>&)>;
using TrackRestorer = std::function<WriteReport(const std::vector<TrackTags>&)>;

// The editor's open session: every step changes the vocabulary and, through the writer, the tracks; each step can be
// undone while the session lives (the editor closing ends it). Undo writes the files back to what they held before
// the step (another rewrite, so their revision goes up again); a file that refused the step was not changed.
class EditSession
{
public:
    EditSession(tags::Vocabulary, TrackWriter, TrackRestorer);

    const tags::Vocabulary& vocabulary() const { return words; }
    // A step on the vocabulary alone (order, colour, a group's name, a new tag...): empty when done.
    juce::String edit(const std::function<juce::String(tags::Vocabulary&)>&);
    // Rename, merge, delete: the vocabulary first (refused: nothing written), then the tracks.
    WriteReport change(const std::vector<Change>&);
    // DELETE GROUP: its tags off the tracks, the group away; one step.
    WriteReport removeGroup(int group);

    bool canUndo() const { return !steps.empty(); }
    bool undo();

private:
    struct Step
    {
        tags::Vocabulary vocabulary;
        std::vector<TrackTags> tracks;
    };
    WriteReport carryOut(const std::vector<Change>&, const std::function<juce::String(tags::Vocabulary&)>& vocabularyStep);

    tags::Vocabulary words;
    TrackWriter write;
    TrackRestorer restore;
    std::vector<Step> steps;
};
} // namespace tagedit
